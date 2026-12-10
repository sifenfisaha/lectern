// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdf/document.h"

#include <poppler-annotation.h>
#include <poppler-converter.h>
#include <poppler-link.h>
#include <poppler-qt6.h>

#include <QBitArray>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <QVariant>

namespace lectern::pdf {

namespace {

using PopplerDoc = std::unique_ptr<Poppler::Document>;

const QSet<Poppler::Annotation::SubType> kOverlaySubtypes{
    Poppler::Annotation::AHighlight, Poppler::Annotation::AInk, Poppler::Annotation::AText};

std::expected<PopplerDoc, LoadError> loadPoppler(const QString &path, const QByteArray &password)
{
    if (!QFileInfo(path).isReadable())
        return std::unexpected(LoadError{LoadError::Kind::Unreadable, QStringLiteral("Cannot read %1").arg(path)});

    PopplerDoc doc = Poppler::Document::load(path, password, password);
    if (!doc)
        return std::unexpected(LoadError{LoadError::Kind::Damaged, QStringLiteral("%1 is not a readable PDF").arg(path)});
    if (doc->isLocked())
        return std::unexpected(LoadError{LoadError::Kind::NeedsPassword, QStringLiteral("%1 needs a password").arg(path)});

    doc->setRenderHint(Poppler::Document::Antialiasing);
    doc->setRenderHint(Poppler::Document::TextAntialiasing);
    doc->setRenderHint(Poppler::Document::ThinLineSolid);
    return doc;
}

// Poppler expresses annotation and link geometry as fractions of the page size.
QRectF toPoints(const QRectF &normalized, const QSizeF &page)
{
    return QRectF(normalized.x() * page.width(), normalized.y() * page.height(),
                  normalized.width() * page.width(), normalized.height() * page.height())
        .normalized();
}

QPointF toPoints(const QPointF &normalized, const QSizeF &page)
{
    return QPointF(normalized.x() * page.width(), normalized.y() * page.height());
}

QRectF toNormalized(const QRectF &points, const QSizeF &page)
{
    return QRectF(points.x() / page.width(), points.y() / page.height(),
                  points.width() / page.width(), points.height() / page.height());
}

QPointF toNormalized(const QPointF &points, const QSizeF &page)
{
    return QPointF(points.x() / page.width(), points.y() / page.height());
}

Poppler::HighlightAnnotation::HighlightType toPopplerMarkup(AnnotationKind kind)
{
    switch (kind) {
    case AnnotationKind::Underline: return Poppler::HighlightAnnotation::Underline;
    case AnnotationKind::Strikeout: return Poppler::HighlightAnnotation::StrikeOut;
    case AnnotationKind::Squiggly: return Poppler::HighlightAnnotation::Squiggly;
    default: return Poppler::HighlightAnnotation::Highlight;
    }
}

AnnotationKind fromPopplerMarkup(Poppler::HighlightAnnotation::HighlightType type)
{
    switch (type) {
    case Poppler::HighlightAnnotation::Underline: return AnnotationKind::Underline;
    case Poppler::HighlightAnnotation::StrikeOut: return AnnotationKind::Strikeout;
    case Poppler::HighlightAnnotation::Squiggly: return AnnotationKind::Squiggly;
    default: return AnnotationKind::Highlight;
    }
}

// Writes every field of `a` that its kind uses onto the Poppler annotation.
void applyTo(Poppler::Annotation *target, const Annotation &a, const QSizeF &page)
{
    Poppler::Annotation::Style style = target->style();
    QColor opaque = a.color;
    opaque.setAlpha(255);
    style.setColor(opaque);
    style.setOpacity(a.color.alphaF());

    switch (a.kind) {
    case AnnotationKind::Ink: {
        auto *ink = static_cast<Poppler::InkAnnotation *>(target);
        QList<QVector<QPointF>> paths;
        for (const auto &stroke : a.strokes) {
            QVector<QPointF> path;
            path.reserve(stroke.size());
            for (const QPointF &p : stroke)
                path.append(toNormalized(p, page));
            paths.append(path);
        }
        ink->setInkPaths(paths);
        style.setWidth(a.strokeWidth);
        break;
    }
    case AnnotationKind::Note:
        static_cast<Poppler::TextAnnotation *>(target)->setTextIcon(QStringLiteral("Comment"));
        break;
    default: {
        auto *markup = static_cast<Poppler::HighlightAnnotation *>(target);
        markup->setHighlightType(toPopplerMarkup(a.kind));
        QList<Poppler::HighlightAnnotation::Quad> quads;
        for (const QRectF &rect : a.rects) {
            const QRectF n = toNormalized(rect, page);
            Poppler::HighlightAnnotation::Quad quad;
            quad.points[0] = n.topLeft();
            quad.points[1] = n.topRight();
            quad.points[2] = n.bottomRight();
            quad.points[3] = n.bottomLeft();
            quad.capStart = false;
            quad.capEnd = false;
            quad.feather = 0.1;
            quads.append(quad);
        }
        markup->setHighlightQuads(quads);
        break;
    }
    }

    target->setStyle(style);
    target->setBoundary(toNormalized(a.bounds(), page));
    target->setContents(a.text);
    if (!a.author.isEmpty() || !target->author().isEmpty())
        target->setAuthor(a.author);
    target->setUniqueName(a.id);
    if (a.created.isValid())
        target->setCreationDate(a.created);
    target->setModificationDate(a.modified.isValid() ? a.modified : QDateTime::currentDateTime());
}

std::unique_ptr<Poppler::Annotation> makePoppler(AnnotationKind kind)
{
    switch (kind) {
    case AnnotationKind::Ink: return std::make_unique<Poppler::InkAnnotation>();
    case AnnotationKind::Note: return std::make_unique<Poppler::TextAnnotation>(Poppler::TextAnnotation::Linked);
    default: return std::make_unique<Poppler::HighlightAnnotation>();
    }
}

// Returns nothing for annotation types the reader does not edit (free text, stamps, widgets).
std::optional<Annotation> fromPoppler(const Poppler::Annotation &source, PageIndex pageIndex, const QSizeF &page)
{
    Annotation a;
    a.page = pageIndex;

    switch (source.subType()) {
    case Poppler::Annotation::AHighlight: {
        const auto &markup = static_cast<const Poppler::HighlightAnnotation &>(source);
        a.kind = fromPopplerMarkup(markup.highlightType());
        for (const auto &quad : markup.highlightQuads()) {
            QRectF rect(quad.points[0], QSizeF(0, 0));
            for (int i = 1; i < 4; ++i) {
                rect.setLeft(std::min(rect.left(), quad.points[i].x()));
                rect.setRight(std::max(rect.right(), quad.points[i].x()));
                rect.setTop(std::min(rect.top(), quad.points[i].y()));
                rect.setBottom(std::max(rect.bottom(), quad.points[i].y()));
            }
            a.rects.append(toPoints(rect, page));
        }
        break;
    }
    case Poppler::Annotation::AInk: {
        const auto &ink = static_cast<const Poppler::InkAnnotation &>(source);
        a.kind = AnnotationKind::Ink;
        for (const auto &path : ink.inkPaths()) {
            QVector<QPointF> stroke;
            stroke.reserve(path.size());
            for (const QPointF &p : path)
                stroke.append(toPoints(p, page));
            a.strokes.append(stroke);
        }
        a.strokeWidth = source.style().width();
        break;
    }
    case Poppler::Annotation::AText: {
        if (static_cast<const Poppler::TextAnnotation &>(source).textType() != Poppler::TextAnnotation::Linked)
            return std::nullopt;
        a.kind = AnnotationKind::Note;
        a.position = toPoints(source.boundary(), page).topLeft();
        break;
    }
    default:
        return std::nullopt;
    }

    a.id = source.uniqueName();
    a.color = source.style().color();
    if (!a.color.isValid())
        a.color = QColor(255, 212, 0);
    a.color.setAlphaF(source.style().opacity());
    a.text = source.contents();
    a.author = source.author();
    a.created = source.creationDate();
    a.modified = source.modificationDate();
    return a;
}

PageIndex destinationPage(const Poppler::LinkDestination &dest, int pageCount)
{
    const int page = dest.pageNumber() - 1;
    return page >= 0 && page < pageCount ? page : -1;
}

bool abortTrampoline(const QVariant &closure)
{
    const auto *shouldAbort = static_cast<const std::function<bool()> *>(closure.value<void *>());
    return shouldAbort && *shouldAbort && (*shouldAbort)();
}

} // namespace

// ---------------------------------------------------------------------------------------------
// View

struct View::Impl {
    PopplerDoc doc;
    mutable QBitArray overlayKindsHidden; ///< Pages whose overlay-kind annotations are already hidden.

    // Marks the annotations the app paints itself as hidden in this private copy of the
    // document, so Poppler leaves them out of the raster. The copy is never saved.
    void hideOverlayKinds(Poppler::Page &page, PageIndex index) const
    {
        if (overlayKindsHidden.testBit(index))
            return;
        for (const auto &annotation : page.annotations(kOverlaySubtypes))
            annotation->setFlags(annotation->flags() | Poppler::Annotation::Hidden);
        overlayKindsHidden.setBit(index);
    }
};

View::View() : d(std::make_unique<Impl>()) {}
View::~View() = default;

std::expected<std::unique_ptr<View>, LoadError> View::open(const QString &path, const QByteArray &password)
{
    auto loaded = loadPoppler(path, password);
    if (!loaded)
        return std::unexpected(loaded.error());

    std::unique_ptr<View> view(new View);
    view->d->doc = std::move(*loaded);
    view->d->overlayKindsHidden.resize(view->d->doc->numPages());
    return view;
}

int View::pageCount() const
{
    return d->doc->numPages();
}

QSizeF View::pageSize(PageIndex page) const
{
    const auto p = d->doc->page(page);
    return p ? p->pageSizeF() : QSizeF();
}

QImage View::render(PageIndex page, double scale, QRect clip, const std::function<bool()> &shouldAbort) const
{
    const auto p = d->doc->page(page);
    if (!p)
        return {};
    d->hideOverlayKinds(*p, page);

    const double dpi = 72.0 * scale;
    const int x = clip.isEmpty() ? -1 : clip.x();
    const int y = clip.isEmpty() ? -1 : clip.y();
    const int w = clip.isEmpty() ? -1 : clip.width();
    const int h = clip.isEmpty() ? -1 : clip.height();
    QImage image = p->renderToImage(dpi, dpi, x, y, w, h, Poppler::Page::Rotate0, nullptr, nullptr, abortTrampoline,
                                    QVariant::fromValue(static_cast<void *>(const_cast<std::function<bool()> *>(&shouldAbort))));
    if (shouldAbort && shouldAbort())
        return {};
    return image;
}

QVector<RawWord> View::words(PageIndex page) const
{
    const auto p = d->doc->page(page);
    if (!p)
        return {};

    QVector<RawWord> words;
    const auto boxes = p->textList();
    words.reserve(int(boxes.size()));
    for (const auto &box : boxes) {
        RawWord word;
        word.text = box->text();
        word.box = box->boundingBox();
        word.spaceAfter = box->hasSpaceAfter();
        word.charBoxes.reserve(word.text.size());
        for (int i = 0; i < word.text.size(); ++i)
            word.charBoxes.append(box->charBoundingBox(i));
        words.append(std::move(word));
    }
    return words;
}

QVector<Link> View::links(PageIndex page) const
{
    const auto p = d->doc->page(page);
    if (!p)
        return {};

    const QSizeF size = p->pageSizeF();
    QVector<Link> links;
    for (const auto &source : p->links()) {
        Link link;
        link.area = toPoints(source->linkArea(), size);

        if (source->linkType() == Poppler::Link::Goto) {
            const auto *go = static_cast<const Poppler::LinkGoto *>(source.get());
            const Poppler::LinkDestination dest = go->destination();
            if (go->isExternal()) {
                link.kind = Link::Kind::File;
                link.file = go->fileName();
                link.page = dest.pageNumber() - 1;
            } else {
                link.kind = Link::Kind::GoTo;
                link.page = destinationPage(dest, d->doc->numPages());
                if (link.page < 0)
                    continue;
                const QSizeF targetSize = pageSize(link.page);
                link.hasTarget = dest.isChangeTop() || dest.isChangeLeft();
                link.target = QPointF(dest.isChangeLeft() ? dest.left() * targetSize.width() : 0.0,
                                      dest.isChangeTop() ? dest.top() * targetSize.height() : 0.0);
            }
        } else if (source->linkType() == Poppler::Link::Browse) {
            link.kind = Link::Kind::Uri;
            link.uri = static_cast<const Poppler::LinkBrowse *>(source.get())->url();
        } else {
            continue;
        }
        links.append(link);
    }
    return links;
}

// ---------------------------------------------------------------------------------------------
// Document

struct Document::Impl {
    PopplerDoc doc;
    QString path;
    bool unsavedChanges = false;

    QVector<OutlineNode> convertOutline(const QVector<Poppler::OutlineItem> &items) const
    {
        QVector<OutlineNode> nodes;
        nodes.reserve(items.size());
        for (const Poppler::OutlineItem &item : items) {
            OutlineNode node;
            node.title = clipped(item.name().simplified(), kLabelChars);
            node.uri = item.uri();
            if (const auto dest = item.destination()) {
                node.page = destinationPage(*dest, doc->numPages());
                if (node.page >= 0 && dest->isChangeTop()) {
                    if (const auto target = doc->page(node.page))
                        node.top = dest->top() * target->pageSizeF().height();
                }
            }
            if (item.hasChildren())
                node.children = convertOutline(item.children());
            nodes.append(std::move(node));
        }
        return nodes;
    }

    // Finds the Poppler annotation with this id among the kinds the reader edits.
    std::unique_ptr<Poppler::Annotation> find(Poppler::Page &page, const QString &id) const
    {
        for (auto &annotation : page.annotations(kOverlaySubtypes)) {
            if (annotation->uniqueName() == id)
                return std::move(annotation);
        }
        return nullptr;
    }
};

Document::Document() : d(std::make_unique<Impl>()) {}
Document::~Document() = default;

std::expected<std::unique_ptr<Document>, LoadError> Document::open(const QString &path, const QByteArray &password)
{
    auto loaded = loadPoppler(path, password);
    if (!loaded)
        return std::unexpected(loaded.error());

    std::unique_ptr<Document> document(new Document);
    document->d->doc = std::move(*loaded);
    document->d->path = path;
    return document;
}

QString Document::path() const
{
    return d->path;
}

DocInfo Document::info() const
{
    DocInfo info;
    info.title = clipped(d->doc->info(QStringLiteral("Title")).simplified(), kLabelChars);
    info.author = clipped(d->doc->info(QStringLiteral("Author")).simplified(), kLabelChars);
    info.subject = clipped(d->doc->info(QStringLiteral("Subject")).simplified(), kDescriptionChars);
    info.keywords = clipped(d->doc->info(QStringLiteral("Keywords")).simplified(), kDescriptionChars);
    info.creator = clipped(d->doc->info(QStringLiteral("Creator")).simplified(), kLabelChars);
    info.producer = clipped(d->doc->info(QStringLiteral("Producer")).simplified(), kLabelChars);
    info.created = d->doc->creationDate();
    info.modified = d->doc->modificationDate();
    QByteArray updateId;
    d->doc->getPdfId(&info.permanentId, &updateId);
    info.pageCount = d->doc->numPages();
    info.encrypted = d->doc->isEncrypted();
    return info;
}

int Document::pageCount() const
{
    return d->doc->numPages();
}

QSizeF Document::pageSize(PageIndex page) const
{
    const auto p = d->doc->page(page);
    return p ? p->pageSizeF() : QSizeF();
}

QString Document::pageLabel(PageIndex page) const
{
    const auto p = d->doc->page(page);
    return p ? p->label() : QString();
}

QVector<OutlineNode> Document::outline() const
{
    return d->convertOutline(d->doc->outline());
}

QVector<Attachment> Document::attachments() const
{
    QVector<Attachment> attachments;
    const auto files = d->doc->embeddedFiles();
    for (int i = 0; i < files.size(); ++i) {
        const Poppler::EmbeddedFile *file = files.at(i);
        if (!file->isValid())
            continue;
        Attachment attachment;
        attachment.index = i;
        attachment.name = clipped(file->name(), kLabelChars);
        attachment.description = clipped(file->description(), kDescriptionChars);
        attachment.mimeType = clipped(file->mimeType(), kLabelChars);
        attachment.size = file->size();
        attachment.created = file->createDate();
        attachment.modified = file->modDate();
        attachments.append(attachment);
    }
    return attachments;
}

QByteArray Document::attachmentData(int index) const
{
    const auto files = d->doc->embeddedFiles();
    if (index < 0 || index >= files.size() || !files.at(index)->isValid())
        return {};
    return files.at(index)->data();
}

QVector<Annotation> Document::annotations(PageIndex page) const
{
    const auto p = d->doc->page(page);
    if (!p)
        return {};

    const QSizeF size = p->pageSizeF();
    QVector<Annotation> annotations;
    for (const auto &source : p->annotations(kOverlaySubtypes)) {
        auto converted = fromPoppler(*source, page, size);
        if (!converted)
            continue;
        if (converted->id.isEmpty()) {
            converted->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            source->setUniqueName(converted->id);
        }
        annotations.append(std::move(*converted));
    }
    return annotations;
}

void Document::addAnnotation(const Annotation &annotation)
{
    const auto p = d->doc->page(annotation.page);
    if (!p)
        return;
    const auto created = makePoppler(annotation.kind);
    applyTo(created.get(), annotation, p->pageSizeF());
    p->addAnnotation(created.get());
    d->unsavedChanges = true;
}

bool Document::updateAnnotation(const Annotation &annotation)
{
    const auto p = d->doc->page(annotation.page);
    if (!p)
        return false;
    const auto existing = d->find(*p, annotation.id);
    if (!existing)
        return false;
    applyTo(existing.get(), annotation, p->pageSizeF());
    d->unsavedChanges = true;
    return true;
}

bool Document::removeAnnotation(PageIndex page, const QString &id)
{
    const auto p = d->doc->page(page);
    if (!p)
        return false;
    auto existing = d->find(*p, id);
    if (!existing)
        return false;
    p->removeAnnotation(existing.release()); // Poppler destroys the object it is given.
    d->unsavedChanges = true;
    return true;
}

bool Document::hasUnsavedChanges() const
{
    return d->unsavedChanges;
}

std::expected<void, QString> Document::save(const QString &path)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return std::unexpected(QStringLiteral("Cannot write %1: %2").arg(path, file.errorString()));

    const auto converter = d->doc->pdfConverter();
    converter->setOutputDevice(&file);
    converter->setPDFOptions(converter->pdfOptions() | Poppler::PDFConverter::WithChanges);
    if (!converter->convert()) {
        file.cancelWriting();
        return std::unexpected(QStringLiteral("Cannot save %1").arg(path));
    }
    if (!file.commit())
        return std::unexpected(QStringLiteral("Cannot replace %1: %2").arg(path, file.errorString()));

    if (QFileInfo(path) == QFileInfo(d->path))
        d->unsavedChanges = false;
    return {};
}

} // namespace lectern::pdf
