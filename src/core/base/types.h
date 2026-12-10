// SPDX-License-Identifier: GPL-3.0-or-later
// Shared data shapes. Every module speaks in these types; none of them names Poppler, SQLite or QML.
//
// Geometry convention: page coordinates are PDF points (1/72 inch) measured from the
// top-left corner of the page as displayed, y pointing down, with the page's own
// rotation already applied.
#pragma once

#include <QByteArray>
#include <QColor>
#include <QDateTime>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>

#include <memory>

namespace lectern {

/// Zero-based page number.
using PageIndex = int;

/// How much is shown of a string that comes from outside the program. A file, a plugin and the
/// clipboard decide how long their strings are, and a megabyte of title held the window for 1.2 s
/// wherever a title is drawn. A label is cut where it enters the program. Text the reader edits,
/// saves or follows is kept whole, and only what a list or a notice shows of it is cut.
constexpr qsizetype kLabelChars = 300;        ///< A title, a name, a place.
constexpr qsizetype kDescriptionChars = 2000; ///< A subject, a description, a certificate's subject.
constexpr qsizetype kExcerptChars = 500;      ///< What a row shows of a note, a quote or a match.

/// `text` when it has at most `limit` UTF-16 units, else its first `limit` followed by "…".
/// A surrogate pair is never split.
QString clipped(const QString &text, qsizetype limit);

/// One word as a text source emits it (the PDF engine or OCR), in the source's own order.
struct RawWord {
    QString text;
    QRectF box;
    QVector<QRectF> charBoxes; ///< One box per UTF-16 unit of `text`.
    bool spaceAfter = false;
};

/// A run of `PageText::text` that sits on one visual line. `[begin, end)` includes the
/// trailing '\n'.
struct TextLine {
    int begin = 0;
    int end = 0;
    QRectF box;
    int block = 0;
};

/// Consecutive lines that form one paragraph-like block of a single column.
struct TextBlock {
    int beginLine = 0;
    int endLine = 0;
    QRectF box;
};

/// The text of one page in reading order, with one box per character.
///
/// Invariants: `text.size() == boxes.size()`. Words on a line are separated by one ' '.
/// Every line ends with '\n'. Separator characters carry a thin box at the gap they fill.
/// Because indexes into `text` are also indexes into `boxes`, a search hit, a selection,
/// a spoken word and a diff span are all just `[begin, end)` ranges.
struct PageText {
    PageIndex page = -1;
    QSizeF pageSize;
    QString text;
    QVector<QRectF> boxes;
    QVector<TextLine> lines;
    QVector<TextBlock> blocks;
    bool fromOcr = false;

    /// False for a slim copy, which keeps the text, lines and blocks but drops `boxes` to save
    /// memory. Functions that need character geometry say so; the rest accept a slim page.
    bool hasGeometry() const { return boxes.size() == text.size(); }

    bool isEmpty() const { return text.isEmpty(); }
};
using PageTextPtr = std::shared_ptr<const PageText>;

/// A half-open range of characters on one page.
struct TextRange {
    PageIndex page = -1;
    int begin = 0;
    int end = 0;

    bool isEmpty() const { return end <= begin; }
    int length() const { return end > begin ? end - begin : 0; }
    friend bool operator==(const TextRange &, const TextRange &) = default;
};

enum class AnnotationKind { Highlight, Underline, Strikeout, Squiggly, Ink, Note };

/// An annotation the reader can create and edit. It is stored inside the PDF as a standard
/// annotation, so other readers show it too.
struct Annotation {
    QString id; ///< Unique name, stored as /NM.
    AnnotationKind kind = AnnotationKind::Highlight;
    PageIndex page = -1;
    QColor color;
    QVector<QRectF> rects;             ///< Text markup: one rect per line run.
    QVector<QVector<QPointF>> strokes; ///< Ink: one polyline per stroke.
    double strokeWidth = 2.0;          ///< Ink width in points.
    QPointF position;                  ///< Note: top-left corner of its icon.
    QString text;                      ///< Note body, or the comment attached to a markup or ink.
    QString author;
    QDateTime created;
    QDateTime modified;

    bool isTextMarkup() const { return kind != AnnotationKind::Ink && kind != AnnotationKind::Note; }
    /// Smallest rect that contains the annotation.
    QRectF bounds() const;
};

/// Side length of a note icon in points.
inline constexpr double kNoteIconSize = 20.0;

struct OutlineNode {
    QString title;
    PageIndex page = -1; ///< -1 when the entry points outside the document.
    double top = 0.0;    ///< Distance from the top of the target page in points.
    QString uri;
    QVector<OutlineNode> children;
};

struct Link {
    enum class Kind { GoTo, Uri, File };
    Kind kind = Kind::GoTo;
    QRectF area;
    PageIndex page = -1;  ///< GoTo target page. For File links, the page in the other file or -1.
    QPointF target;       ///< GoTo target position on that page in points.
    bool hasTarget = false;
    QString uri;          ///< Uri links.
    QString file;         ///< File links: path of the other document as written in the PDF.
};

struct Attachment {
    int index = -1;
    QString name;
    QString description;
    QString mimeType;
    qint64 size = 0;
    QDateTime created;
    QDateTime modified;
};

struct DocInfo {
    QString title;
    QString author;
    QString subject;
    QString keywords;
    QString creator;
    QString producer;
    QDateTime created;
    QDateTime modified;
    QByteArray permanentId; ///< First element of the trailer /ID. Empty when the file has none.
    int pageCount = 0;
    bool encrypted = false;
};

} // namespace lectern
