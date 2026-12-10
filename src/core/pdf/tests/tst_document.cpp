// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdf/document.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace lectern;

namespace {

QString fixture(const char *name)
{
    return QStringLiteral(LECTERN_FIXTURES_DIR "/") + QLatin1String(name);
}

// Counts pixels that look like the yellow highlight colour used in these tests.
int yellowPixels(const QImage &image)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb p = image.pixel(x, y);
            if (qRed(p) > 200 && qGreen(p) > 180 && qBlue(p) < 140)
                ++count;
        }
    }
    return count;
}

QRectF boxOfWord(const QVector<RawWord> &words, const QString &text)
{
    for (const RawWord &word : words) {
        if (word.text == text)
            return word.box;
    }
    return {};
}

Annotation makeHighlight(const QRectF &rect)
{
    Annotation a;
    a.id = QStringLiteral("highlight-1");
    a.kind = AnnotationKind::Highlight;
    a.page = 0;
    a.color = QColor(255, 224, 60);
    a.rects = {rect};
    a.text = QStringLiteral("a comment with ünïcode");
    a.author = QStringLiteral("tester");
    return a;
}

} // namespace

class DocumentTest : public QObject {
    Q_OBJECT

private slots:
    void opensAndDescribesADocument()
    {
        const auto document = pdf::Document::open(fixture("book.pdf"));
        QVERIFY(document.has_value());
        const DocInfo info = (*document)->info();
        QCOMPARE(info.title, QStringLiteral("The Lectern Handbook"));
        QCOMPARE(info.pageCount, 16);
        QVERIFY((*document)->pageSize(0).width() > 400);
    }

    // A megabyte of title held the window for 1.2 s wherever a title is shown, and an attachment
    // named with a million characters froze its panel for 52 s. A file decides how long its
    // strings are, so labels are cut where they enter. What the reader may edit, save or follow
    // is data and stays whole: a note's text and author, a link's address.
    void labelsFromAFileAreCutAndItsDataIsNot()
    {
        const auto document = pdf::Document::open(fixture("hostile/long.pdf"));
        QVERIFY(document.has_value());
        const auto isCut = [](const QString &text, const QString &start, qsizetype limit) {
            return text.startsWith(start) && text.endsWith(u'…') && text.size() == limit + 1;
        };

        const DocInfo info = (*document)->info();
        QVERIFY2(isCut(info.title, QStringLiteral("Title word"), 300), qPrintable(QString::number(info.title.size())));
        QVERIFY2(isCut(info.author, QStringLiteral("Author word"), 300), qPrintable(QString::number(info.author.size())));
        QVERIFY2(isCut(info.creator, QStringLiteral("Creator word"), 300), qPrintable(QString::number(info.creator.size())));
        QVERIFY2(isCut(info.producer, QStringLiteral("Producer word"), 300), qPrintable(QString::number(info.producer.size())));
        QVERIFY2(isCut(info.subject, QStringLiteral("Subject word"), 2000), qPrintable(QString::number(info.subject.size())));
        QVERIFY2(isCut(info.keywords, QStringLiteral("Keywords word"), 2000), qPrintable(QString::number(info.keywords.size())));

        const QVector<OutlineNode> outline = (*document)->outline();
        QCOMPARE(outline.size(), 1);
        QVERIFY2(isCut(outline.first().title, QStringLiteral("Outline word"), 300), qPrintable(QString::number(outline.first().title.size())));

        const QVector<Attachment> attachments = (*document)->attachments();
        QCOMPARE(attachments.size(), 1);
        QVERIFY2(isCut(attachments.first().name, QStringLiteral("nnnn"), 300), qPrintable(QString::number(attachments.first().name.size())));
        QVERIFY2(isCut(attachments.first().description, QStringLiteral("Described word"), 2000),
                 qPrintable(QString::number(attachments.first().description.size())));

        QString noteText;
        QString noteAuthor;
        QString comment;
        for (const Annotation &annotation : (*document)->annotations(0)) {
            if (annotation.kind == AnnotationKind::Note) {
                noteText = annotation.text;
                noteAuthor = annotation.author;
            } else if (annotation.kind == AnnotationKind::Highlight) {
                comment = annotation.text;
            }
        }
        // Nothing shows a note's author, and saving writes it back, so it is data too.
        QCOMPARE(noteAuthor.size(), 5009);
        QCOMPARE(noteText.size(), 5005);
        QCOMPARE(comment.size(), 5008);

        const auto view = pdf::View::open(fixture("hostile/long.pdf"));
        QVERIFY(view.has_value());
        const QVector<Link> links = (*view)->links(0);
        QCOMPARE(links.size(), 1);
        QCOMPARE(links.first().uri.size(), 5023);
    }

    void reportsUnreadableAndDamagedFiles()
    {
        const auto missing = pdf::Document::open(fixture("does-not-exist.pdf"));
        QVERIFY(!missing.has_value());
        QCOMPARE(missing.error().kind, pdf::LoadError::Kind::Unreadable);

        const auto notPdf = pdf::Document::open(fixture("make-fixtures.sh"));
        QVERIFY(!notPdf.has_value());
        QCOMPARE(notPdf.error().kind, pdf::LoadError::Kind::Damaged);
    }

    void asksForAPasswordAndAcceptsIt()
    {
        const auto locked = pdf::Document::open(fixture("encrypted.pdf"));
        QVERIFY(!locked.has_value());
        QCOMPARE(locked.error().kind, pdf::LoadError::Kind::NeedsPassword);

        const auto unlocked = pdf::Document::open(fixture("encrypted.pdf"), "reader");
        QVERIFY(unlocked.has_value());
        QCOMPARE((*unlocked)->pageCount(), 1);
    }

    void readsTheOutlineWithNesting()
    {
        const auto document = pdf::Document::open(fixture("book.pdf"));
        QVERIFY(document.has_value());
        const QVector<OutlineNode> outline = (*document)->outline();
        QVERIFY(outline.size() >= 5);

        const auto chapter = std::find_if(outline.begin(), outline.end(),
                                          [](const OutlineNode &n) { return n.title == QStringLiteral("2 Memory"); });
        QVERIFY(chapter != outline.end());
        QVERIFY(chapter->page > 0);
        QCOMPARE(chapter->children.size(), 3);
        QCOMPARE(chapter->children.at(1).title, QStringLiteral("2.2 Spaced Review"));
        QCOMPARE(chapter->children.at(1).children.size(), 1);
    }

    void extractsWordsWithCharacterBoxes()
    {
        const auto view = pdf::View::open(fixture("twocol.pdf"));
        QVERIFY(view.has_value());
        const QVector<RawWord> words = (*view)->words(0);
        QVERIFY(words.size() > 250);

        const QRectF quick = boxOfWord(words, QStringLiteral("quick"));
        QVERIFY(quick.isValid());
        for (const RawWord &word : words) {
            QCOMPARE(word.charBoxes.size(), word.text.size());
            if (word.text == QStringLiteral("quick")) {
                QVERIFY(word.charBoxes.first().left() >= quick.left() - 0.5);
                QVERIFY(word.charBoxes.last().right() <= quick.right() + 0.5);
            }
        }
    }

    void readsInternalAndExternalLinks()
    {
        const auto view = pdf::View::open(fixture("book.pdf"));
        QVERIFY(view.has_value());
        const QVector<Link> links = (*view)->links(1); // the contents page

        int internal = 0;
        int external = 0;
        for (const Link &link : links) {
            QVERIFY(link.area.width() > 5 && link.area.height() > 5);
            if (link.kind == Link::Kind::GoTo) {
                ++internal;
                QVERIFY(link.page >= 2);
            } else if (link.kind == Link::Kind::Uri) {
                ++external;
                QCOMPARE(link.uri, QStringLiteral("https://example.org/handbook"));
            }
        }
        QCOMPARE(internal, 4);
        QCOMPARE(external, 1);
    }

    void rendersWholePagesAndClips()
    {
        const auto view = pdf::View::open(fixture("twocol.pdf"));
        QVERIFY(view.has_value());
        const QSizeF size = (*view)->pageSize(0);

        const QImage whole = (*view)->render(0, 2.0);
        QCOMPARE(whole.width(), qRound(size.width() * 2.0));

        const QImage clip = (*view)->render(0, 2.0, QRect(100, 200, 256, 128));
        QCOMPARE(clip.size(), QSize(256, 128));
        QCOMPARE(clip.pixel(10, 10), whole.pixel(110, 210));

        const QImage aborted = (*view)->render(0, 2.0, {}, [] { return true; });
        QVERIFY(aborted.isNull());
        QVERIFY((*view)->render(99, 1.0).isNull());
    }

    void listsAndExtractsAttachments()
    {
        const auto document = pdf::Document::open(fixture("attachments.pdf"));
        QVERIFY(document.has_value());
        const QVector<Attachment> attachments = (*document)->attachments();
        QCOMPARE(attachments.size(), 2);

        const auto notes = std::find_if(attachments.begin(), attachments.end(),
                                        [](const Attachment &a) { return a.name == QStringLiteral("notes.txt"); });
        QVERIFY(notes != attachments.end());
        QCOMPARE(notes->description, QStringLiteral("Plain text notes"));
        QCOMPARE((*document)->attachmentData(notes->index), QByteArray("Meeting notes\nBring the lamp budget.\n"));
        QVERIFY((*document)->attachmentData(99).isEmpty());
    }

    void savesAnnotationsInsideThePdf()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("annotated.pdf"));
        QVERIFY(QFile::copy(fixture("twocol.pdf"), path));

        QRectF quick;
        {
            const auto view = pdf::View::open(path);
            QVERIFY(view.has_value());
            quick = boxOfWord((*view)->words(0), QStringLiteral("quick"));
        }

        Annotation ink;
        ink.id = QStringLiteral("ink-1");
        ink.kind = AnnotationKind::Ink;
        ink.page = 0;
        ink.color = QColor(229, 57, 53);
        ink.strokeWidth = 2.5;
        ink.strokes = {{QPointF(80, 700), QPointF(120, 715), QPointF(180, 698)}, {QPointF(90, 730), QPointF(160, 735)}};

        Annotation note;
        note.id = QStringLiteral("note-1");
        note.kind = AnnotationKind::Note;
        note.page = 0;
        note.color = QColor(255, 193, 7);
        note.position = QPointF(520, 40);
        note.text = QStringLiteral("remember this");

        {
            const auto document = pdf::Document::open(path);
            QVERIFY(document.has_value());
            QVERIFY(!(*document)->hasUnsavedChanges());
            (*document)->addAnnotation(makeHighlight(quick));
            (*document)->addAnnotation(ink);
            (*document)->addAnnotation(note);
            QVERIFY((*document)->hasUnsavedChanges());
            const auto saved = (*document)->save(path);
            QVERIFY2(saved.has_value(), saved.has_value() ? "" : qPrintable(saved.error()));
            QVERIFY(!(*document)->hasUnsavedChanges());
        }

        const auto reopened = pdf::Document::open(path);
        QVERIFY(reopened.has_value());
        const QVector<Annotation> annotations = (*reopened)->annotations(0);
        QCOMPARE(annotations.size(), 3);
        for (const Annotation &a : annotations) {
            if (a.kind == AnnotationKind::Highlight) {
                QCOMPARE(a.id, QStringLiteral("highlight-1"));
                QCOMPARE(a.text, QStringLiteral("a comment with ünïcode"));
                QCOMPARE(a.author, QStringLiteral("tester"));
                QCOMPARE(a.rects.size(), 1);
                QVERIFY(qAbs(a.rects.first().left() - quick.left()) < 0.01);
                QVERIFY(qAbs(a.rects.first().height() - quick.height()) < 0.01);
                QCOMPARE(a.color.red(), 255);
            } else if (a.kind == AnnotationKind::Ink) {
                QCOMPARE(a.strokes.size(), 2);
                QCOMPARE(a.strokes.first().size(), 3);
                QVERIFY(qAbs(a.strokes.first().at(1).y() - 715) < 0.01);
                QCOMPARE(a.strokeWidth, 2.5);
            } else {
                QCOMPARE(a.kind, AnnotationKind::Note);
                QCOMPARE(a.text, QStringLiteral("remember this"));
                QVERIFY(qAbs(a.position.x() - 520) < 0.01);
            }
        }

        // An independent parser must accept the file and see standard annotation objects.
        const QString qpdf = QStandardPaths::findExecutable(QStringLiteral("qpdf"));
        if (qpdf.isEmpty())
            QSKIP("qpdf is not installed");
        QProcess check;
        check.start(qpdf, {QStringLiteral("--check"), path});
        QVERIFY(check.waitForFinished());
        QCOMPARE(check.exitCode(), 0);

        QProcess dump;
        dump.start(qpdf, {QStringLiteral("--qdf"), QStringLiteral("--object-streams=disable"), path, QStringLiteral("-")});
        QVERIFY(dump.waitForFinished());
        const QByteArray qdf = dump.readAllStandardOutput();
        QVERIFY(qdf.contains("/Subtype /Highlight"));
        QVERIFY(qdf.contains("/QuadPoints"));
        QVERIFY(qdf.contains("/Subtype /Ink"));
        QVERIFY(qdf.contains("/InkList"));
        QVERIFY(qdf.contains("/Subtype /Text"));
    }

    void updatesAndRemovesAnnotations()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("edit.pdf"));
        QVERIFY(QFile::copy(fixture("twocol.pdf"), path));

        const auto document = pdf::Document::open(path);
        QVERIFY(document.has_value());
        Annotation highlight = makeHighlight(QRectF(100, 100, 80, 12));
        (*document)->addAnnotation(highlight);

        highlight.color = QColor(120, 220, 130);
        highlight.text = QStringLiteral("edited");
        highlight.rects = {QRectF(100, 100, 80, 12), QRectF(60, 114, 120, 12)};
        QVERIFY((*document)->updateAnnotation(highlight));

        Annotation unknown = highlight;
        unknown.id = QStringLiteral("nobody");
        QVERIFY(!(*document)->updateAnnotation(unknown));
        QVERIFY((*document)->save(path).has_value());

        const auto second = pdf::Document::open(path);
        QVERIFY(second.has_value());
        QVector<Annotation> annotations = (*second)->annotations(0);
        QCOMPARE(annotations.size(), 1);
        QCOMPARE(annotations.first().text, QStringLiteral("edited"));
        QCOMPARE(annotations.first().rects.size(), 2);
        QCOMPARE(annotations.first().color.green(), 220);

        QVERIFY((*second)->removeAnnotation(0, QStringLiteral("highlight-1")));
        QVERIFY(!(*second)->removeAnnotation(0, QStringLiteral("highlight-1")));
        QVERIFY((*second)->save(path).has_value());

        const auto third = pdf::Document::open(path);
        QVERIFY(third.has_value());
        QVERIFY((*third)->annotations(0).isEmpty());
    }

    void viewLeavesOverlayAnnotationsOutOfTheRaster()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("overlay.pdf"));
        QVERIFY(QFile::copy(fixture("twocol.pdf"), path));
        {
            const auto document = pdf::Document::open(path);
            QVERIFY(document.has_value());
            (*document)->addAnnotation(makeHighlight(QRectF(60, 300, 200, 14)));
            QVERIFY((*document)->save(path).has_value());
        }

        const auto view = pdf::View::open(path);
        QVERIFY(view.has_value());
        QCOMPARE(yellowPixels((*view)->render(0, 1.0)), 0);

        // The file itself still shows the highlight to every other reader.
        const QString pdftoppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
        if (pdftoppm.isEmpty())
            QSKIP("pdftoppm is not installed");
        QProcess render;
        render.start(pdftoppm, {QStringLiteral("-r"), QStringLiteral("72"), QStringLiteral("-png"),
                                QStringLiteral("-singlefile"), path, dir.filePath(QStringLiteral("other"))});
        QVERIFY(render.waitForFinished());
        QVERIFY(yellowPixels(QImage(dir.filePath(QStringLiteral("other.png")))) > 1500);
    }

    void failedSaveKeepsTheExistingFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("keep.pdf"));
        QVERIFY(QFile::copy(fixture("twocol.pdf"), path));
        const qint64 sizeBefore = QFileInfo(path).size();

        const auto document = pdf::Document::open(path);
        QVERIFY(document.has_value());
        (*document)->addAnnotation(makeHighlight(QRectF(60, 300, 200, 14)));
        const auto result = (*document)->save(dir.filePath(QStringLiteral("no-such-dir/out.pdf")));
        QVERIFY(!result.has_value());
        QCOMPARE(QFileInfo(path).size(), sizeBefore);
        QVERIFY((*document)->hasUnsavedChanges());
    }

    void handlesAThreeThousandPageFile()
    {
        if (!QFileInfo::exists(fixture("big.pdf")))
            QSKIP("big.pdf is not generated");
        QElapsedTimer timer;
        timer.start();
        const auto view = pdf::View::open(fixture("big.pdf"));
        QVERIFY(view.has_value());
        QVERIFY((*view)->pageCount() >= 3000);
        QVERIFY(!(*view)->render(2999, 1.0).isNull());
        QVERIFY(!(*view)->words(1500).isEmpty());
        qInfo() << "open, render page 3000 and read page 1501 took" << timer.elapsed() << "ms";
        QVERIFY(timer.elapsed() < 3000);
    }
};

QTEST_GUILESS_MAIN(DocumentTest)
#include "tst_document.moc"
