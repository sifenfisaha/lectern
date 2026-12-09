// SPDX-License-Identifier: GPL-3.0-or-later
#include "ocr/ocr.h"
#include "pdf/document.h"

#include <QElapsedTimer>
#include <QTest>

#include <thread>

using namespace lectern;

namespace {

QString fixture(const char *name)
{
    return QStringLiteral(LECTERN_FIXTURES_DIR "/") + QLatin1String(name);
}

std::unique_ptr<pdf::View> openView(const char *name)
{
    auto view = pdf::View::open(fixture(name));
    if (!view)
        qFatal("cannot open fixture %s", name);
    return std::move(*view);
}

constexpr double kDpi200 = 200.0 / 72.0;

QString bare(const QString &text)
{
    QString s = text;
    while (!s.isEmpty() && s.back().isPunct())
        s.chop(1);
    return s;
}

const RawWord *find(const QVector<RawWord> &words, const QString &text)
{
    for (const RawWord &w : words) {
        if (bare(w.text) == text)
            return &w;
    }
    return nullptr;
}

QString joined(const QVector<RawWord> &words)
{
    QStringList texts;
    for (const RawWord &w : words)
        texts << w.text;
    return texts.join(QLatin1Char(' '));
}

struct Scan {
    QSizeF size;
    QImage image;
};

Scan scanPage(PageIndex page, double scale = kDpi200)
{
    const auto view = openView("scanned.pdf");
    return {view->pageSize(page), view->render(page, scale)};
}

} // namespace

class OcrTest : public QObject {
    Q_OBJECT

private slots:
    void reportsInstalledLanguages()
    {
        QVERIFY(ocr::isAvailable());
        const QStringList languages = ocr::languages();
        QVERIFY2(languages.contains(QLatin1String("eng")), qPrintable(languages.join(',')));
        QVERIFY(!languages.contains(QLatin1String("osd")));
    }

    void readsTheFirstScannedPage()
    {
        const Scan scan = scanPage(0);
        QElapsedTimer timer;
        timer.start();
        const auto words = ocr::recognize(scan.image, scan.size);
        const qint64 first = timer.restart();
        QVERIFY2(words.has_value(), qPrintable(words.error()));
        const auto again = ocr::recognize(scan.image, scan.size);
        const qint64 second = timer.elapsed();
        QVERIFY(again.has_value());
        qInfo("one %dx%d page: %lld ms with engine start, %lld ms warm, %lld words", scan.image.width(),
              scan.image.height(), first, second, qint64(words->size()));

        const RawWord *lantern = find(*words, QStringLiteral("LANTERN"));
        const RawWord *year = find(*words, QStringLiteral("1987"));
        QVERIFY2(lantern && year, qPrintable(joined(*words)));

        // The heading sits above every word of the paragraph.
        const RawWord *scanned = find(*words, QStringLiteral("Scanned"));
        const RawWord *report = find(*words, QStringLiteral("Report"));
        const RawWord *first_word = find(*words, QStringLiteral("This"));
        QVERIFY2(scanned && report && first_word, qPrintable(joined(*words)));
        for (const RawWord *heading : {scanned, report}) {
            QVERIFY(heading->box.bottom() <= first_word->box.top());
            QVERIFY(heading->box.bottom() <= lantern->box.top());
        }
    }

    void readsTheSecondScannedPage()
    {
        const Scan scan = scanPage(1);
        const auto words = ocr::recognize(scan.image, scan.size);
        QVERIFY2(words.has_value(), qPrintable(words.error()));
        QVERIFY2(find(*words, QStringLiteral("HARBOR")), qPrintable(joined(*words)));
        QVERIFY(!find(*words, QStringLiteral("LANTERN")));
    }

    void boxesAreInPagePointsInsideThePage()
    {
        for (PageIndex page : {0, 1}) {
            const Scan scan = scanPage(page);
            const auto words = ocr::recognize(scan.image, scan.size);
            QVERIFY2(words.has_value(), qPrintable(words.error()));
            QVERIFY(!words->isEmpty());
            const QRectF pageRect(QPointF(0, 0), scan.size);
            for (const RawWord &w : *words) {
                QVERIFY2(pageRect.contains(w.box), qPrintable(w.text));
                QVERIFY(!w.box.isEmpty());
                QCOMPARE(w.charBoxes.size(), w.text.size());
                for (const QRectF &c : w.charBoxes)
                    QVERIFY2(w.box.adjusted(-0.01, -0.01, 0.01, 0.01).contains(c), qPrintable(w.text));
                for (qsizetype i = 1; i < w.charBoxes.size(); ++i)
                    QVERIFY(w.charBoxes[i].left() >= w.charBoxes[i - 1].left());
            }
        }

        // The same word lands at the same place in points whatever the raster's resolution.
        const Scan low = scanPage(0, kDpi200);
        const Scan high = scanPage(0, 300.0 / 72.0);
        const auto a = ocr::recognize(low.image, low.size);
        const auto b = ocr::recognize(high.image, high.size);
        QVERIFY(a && b);
        const RawWord *wa = find(*a, QStringLiteral("LANTERN"));
        const RawWord *wb = find(*b, QStringLiteral("LANTERN"));
        QVERIFY(wa && wb);
        QVERIFY2(std::abs(wa->box.left() - wb->box.left()) < 1.0 && std::abs(wa->box.top() - wb->box.top()) < 1.5
                     && std::abs(wa->box.right() - wb->box.right()) < 1.0,
                 qPrintable(QStringLiteral("%1,%2 vs %3,%4").arg(wa->box.left()).arg(wa->box.top())
                                .arg(wb->box.left()).arg(wb->box.top())));
    }

    void wordsOfOneLineShareABaseline()
    {
        const Scan scan = scanPage(0);
        const auto words = ocr::recognize(scan.image, scan.size);
        QVERIFY(words.has_value());
        int pairs = 0;
        for (const RawWord &a : *words) {
            for (const RawWord &b : *words) {
                const double overlap = std::min(a.box.bottom(), b.box.bottom()) - std::max(a.box.top(), b.box.top());
                if (&a == &b || overlap < 0.5 * std::min(a.box.height(), b.box.height()))
                    continue;
                ++pairs;
                QVERIFY2(std::abs(a.box.bottom() - b.box.bottom()) < 1.5, qPrintable(a.text + ' ' + b.text));
            }
        }
        QVERIFY(pairs > 20);
    }

    void reportsErrors()
    {
        const Scan scan = scanPage(0, 1.0);
        const auto missing = ocr::recognize(scan.image, scan.size, QStringLiteral("xx_not_installed"));
        QVERIFY(!missing.has_value());
        QVERIFY(!missing.error().isEmpty());
        QVERIFY(!ocr::recognize(scan.image, scan.size, QStringLiteral("eng+xx_not_installed")).has_value());
        QVERIFY(!ocr::recognize(scan.image, scan.size, QString()).has_value());
        QVERIFY(!ocr::recognize(QImage(), scan.size).has_value());
        QVERIFY(!ocr::recognize(scan.image, QSizeF()).has_value());
    }

    void blankPageHasNoWords()
    {
        QImage blank(600, 850, QImage::Format_RGB32);
        blank.fill(Qt::white);
        const auto words = ocr::recognize(blank, QSizeF(420, 595));
        QVERIFY2(words.has_value(), qPrintable(words.error()));
        QVERIFY(words->isEmpty());
    }

    void decidesWhichPagesNeedOcr()
    {
        const auto scan = openView("scanned.pdf");
        const QImage scanRaster = scan->render(0, 350 / scan->pageSize(0).width());
        QVERIFY(scan->words(0).isEmpty());
        QVERIFY(ocr::needsOcr(scan->words(0), scanRaster));

        const auto twocol = openView("twocol.pdf");
        const QVector<RawWord> native = twocol->words(0);
        QVERIFY(native.size() > 200);
        QVERIFY(!ocr::needsOcr(native, twocol->render(0, 350 / twocol->pageSize(0).width())));

        QImage blank(350, 495, QImage::Format_RGB32);
        blank.fill(Qt::white);
        QVERIFY(!ocr::needsOcr({}, blank));
        QVERIFY(!ocr::needsOcr({}, QImage()));

        // Three stray native words do not make a text layer.
        QVector<RawWord> few(3);
        QVERIFY(ocr::needsOcr(few, scanRaster));
        QVector<RawWord> enough(4);
        QVERIFY(!ocr::needsOcr(enough, scanRaster));
    }

    void twoThreadsRecognizeAtOnce()
    {
        const Scan one = scanPage(0);
        const Scan two = scanPage(1);
        std::expected<QVector<RawWord>, QString> a = std::unexpected(QString()), b = std::unexpected(QString());
        std::thread ta([&] { a = ocr::recognize(one.image, one.size); });
        std::thread tb([&] { b = ocr::recognize(two.image, two.size); });
        ta.join();
        tb.join();
        QVERIFY2(a.has_value(), qPrintable(a.error()));
        QVERIFY2(b.has_value(), qPrintable(b.error()));
        QVERIFY2(find(*a, QStringLiteral("LANTERN")), qPrintable(joined(*a)));
        QVERIFY2(find(*b, QStringLiteral("HARBOR")), qPrintable(joined(*b)));
    }
};

QTEST_GUILESS_MAIN(OcrTest)
#include "tst_ocr.moc"
