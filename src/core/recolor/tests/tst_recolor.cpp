// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdf/document.h"
#include "recolor/recolor.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QTest>

#include <algorithm>
#include <cmath>

using namespace lectern;
using namespace lectern::recolor;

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

QImage renderWidth(const pdf::View &view, PageIndex page, int width)
{
    return view.render(page, width / view.pageSize(page).width());
}

// The PageTheme formula written out independently, in double precision.
QColor reference(const PageTheme &t, const QColor &c)
{
    const double rgb[3] = {c.redF(), c.greenF(), c.blueF()};
    const double paper[3] = {t.paper.redF(), t.paper.greenF(), t.paper.blueF()};
    const double ink[3] = {t.ink.redF(), t.ink.greenF(), t.ink.blueF()};
    const double y = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
    const double s = std::clamp((y - 0.25) / 0.5, 0.0, 1.0);
    const double yc = y + (s * s * (3 - 2 * s) - y) * t.contrast;
    double out[3];
    for (int i = 0; i < 3; ++i) {
        const double grey = ink[i] + (paper[i] - ink[i]) * yc;
        const double o = std::clamp(grey + (rgb[i] - y) * t.chroma, 0.0, 1.0);
        out[i] = rgb[i] + (o - rgb[i]) * t.amount;
    }
    return QColor::fromRgbF(float(out[0]), float(out[1]), float(out[2]), c.alphaF());
}

bool near(const QColor &a, const QColor &b, int tolerance = 1)
{
    return std::abs(a.red() - b.red()) <= tolerance && std::abs(a.green() - b.green()) <= tolerance
        && std::abs(a.blue() - b.blue()) <= tolerance && a.alpha() == b.alpha();
}

double luminance(const QColor &c)
{
    return 0.2126 * c.redF() + 0.7152 * c.greenF() + 0.0722 * c.blueF();
}

QImage whitePage(int width = 350, int height = 495)
{
    QImage page(width, height, QImage::Format_ARGB32_Premultiplied);
    page.fill(Qt::white);
    return page;
}

// Smooth shading in every channel plus per-pixel noise, the way a photograph looks.
void paintPhoto(QImage &page, const QRect &rect, quint32 seed, bool grey = false)
{
    QRandomGenerator rng(seed);
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        for (int x = rect.left(); x <= rect.right(); ++x) {
            const double u = double(x - rect.left()) / rect.width();
            const double v = double(y - rect.top()) / rect.height();
            const int noise = int(rng.bounded(31)) - 15;
            const int r = std::clamp(int(60 + 120 * u + 40 * std::sin(6 * v)) + noise, 0, 255);
            const int g = std::clamp(int(90 + 80 * v + 30 * std::cos(5 * u)) + noise, 0, 255);
            const int b = std::clamp(int(150 - 90 * u * v) + noise, 0, 255);
            page.setPixel(x, y, grey ? qRgb(g, g, g) : qRgb(r, g, b));
        }
    }
}

QRectF normalized(const QRect &rect, const QSize &page)
{
    return QRectF(double(rect.x()) / page.width(), double(rect.y()) / page.height(),
                  double(rect.width()) / page.width(), double(rect.height()) / page.height());
}

bool sameRect(const QRectF &a, const QRectF &b, double tolerance)
{
    return std::abs(a.left() - b.left()) <= tolerance && std::abs(a.top() - b.top()) <= tolerance
        && std::abs(a.right() - b.right()) <= tolerance && std::abs(a.bottom() - b.bottom()) <= tolerance;
}

QString describe(const QVector<QRectF> &regions)
{
    QStringList parts;
    for (const QRectF &r : regions)
        parts << QStringLiteral("(%1,%2 %3x%4)").arg(r.x(), 0, 'f', 3).arg(r.y(), 0, 'f', 3)
                     .arg(r.width(), 0, 'f', 3).arg(r.height(), 0, 'f', 3);
    return parts.join(QLatin1Char(' '));
}

const QList<QColor> kSamples = {Qt::white, Qt::black, QColor(128, 128, 128), QColor(0, 0, 255),
                                QColor(255, 0, 0), QColor(0, 160, 60), QColor(250, 220, 40),
                                QColor(30, 136, 229), QColor(142, 36, 170), QColor(64, 64, 64),
                                QColor(200, 200, 200), QColor(10, 20, 30, 77)};

} // namespace

class RecolorTest : public QObject {
    Q_OBJECT

private slots:
    void whiteBecomesPaperAndBlackBecomesInk_data()
    {
        QTest::addColumn<PageTheme>("theme");
        QTest::newRow("light") << lightTheme();
        QTest::newRow("dark") << darkTheme();
        QTest::newRow("sepia") << sepiaTheme();
        QTest::newRow("high contrast") << highContrastTheme();
    }
    void whiteBecomesPaperAndBlackBecomesInk()
    {
        QFETCH(PageTheme, theme);
        // With amount 0 the light theme leaves white and black as they are, which is its paper
        // and ink.
        QVERIFY(near(apply(theme, QColor(Qt::white)), theme.paper));
        QVERIFY(near(apply(theme, QColor(Qt::black)), theme.ink));
    }

    void themesHaveTheIntendedLook()
    {
        QCOMPARE(lightTheme().amount, 0.0);

        const PageTheme dark = darkTheme();
        QCOMPARE(dark.amount, 1.0);
        QVERIFY(dark.paper.lightnessF() < 0.15 && dark.paper != QColor(Qt::black));
        QVERIFY(dark.paper.blue() > dark.paper.red()); // cool
        QVERIFY(dark.ink.lightnessF() > 0.8 && dark.ink != QColor(Qt::white));
        QVERIFY(dark.pictureDim < 1.0 && dark.pictureDim > 0.8);

        const PageTheme sepia = sepiaTheme();
        QVERIFY(sepia.paper.red() > sepia.paper.blue()); // warm
        QVERIFY(sepia.ink.red() > sepia.ink.blue() && sepia.ink.lightnessF() < 0.4); // brown

        const PageTheme hc = highContrastTheme();
        QCOMPARE(hc.paper, QColor(Qt::black));
        QCOMPARE(hc.ink, QColor(Qt::white));
        QCOMPARE(hc.contrast, 1.0);
    }

    void amountZeroReturnsTheInput()
    {
        for (PageTheme theme : {darkTheme(), sepiaTheme(), highContrastTheme()}) {
            theme.amount = 0.0;
            for (const QColor &c : kSamples)
                QCOMPARE(apply(theme, c), c);
        }
        for (const QColor &c : kSamples)
            QCOMPARE(apply(lightTheme(), c), c);
    }

    void followsTheFormula()
    {
        QRandomGenerator rng(42);
        for (int i = 0; i < 2000; ++i) {
            PageTheme t;
            t.paper = QColor::fromRgb(rng.bounded(256), rng.bounded(256), rng.bounded(256));
            t.ink = QColor::fromRgb(rng.bounded(256), rng.bounded(256), rng.bounded(256));
            t.amount = rng.generateDouble();
            t.chroma = rng.generateDouble() * 1.5;
            t.contrast = rng.generateDouble();
            const QColor c = QColor::fromRgb(rng.bounded(256), rng.bounded(256), rng.bounded(256),
                                             rng.bounded(256));
            const QColor got = apply(t, c);
            const QColor want = reference(t, c);
            if (!near(got, want))
                QFAIL(qPrintable(QStringLiteral("%1 -> %2, formula says %3")
                                     .arg(c.name(QColor::HexArgb), got.name(QColor::HexArgb),
                                          want.name(QColor::HexArgb))));
        }
    }

    void darkKeepsBlueBlueButLighter()
    {
        const QColor blue(0, 0, 255);
        const QColor out = apply(darkTheme(), blue);
        QVERIFY2(out.blue() > out.red() && out.blue() > out.green(), qPrintable(out.name()));
        const double hue = out.hueF() * 360.0;
        QVERIFY2(hue > 200.0 && hue < 260.0, qPrintable(QString::number(hue)));
        QVERIFY(luminance(out) > luminance(blue) + 0.3);
    }

    void highContrastPushesGreysApart()
    {
        const PageTheme hc = highContrastTheme();
        // Dark grey text becomes nearly white, light grey paper nearly black.
        QVERIFY(apply(hc, QColor(60, 60, 60)).lightnessF() > 0.95);
        QVERIFY(apply(hc, QColor(220, 220, 220)).lightnessF() < 0.05);
    }

    void alphaIsPreserved()
    {
        for (const PageTheme &theme : {lightTheme(), darkTheme(), sepiaTheme(), highContrastTheme()}) {
            for (int alpha : {0, 1, 77, 128, 254, 255})
                QCOMPARE(apply(theme, QColor(200, 30, 90, alpha)).alpha(), alpha);
        }
    }

    void invalidColourStaysInvalid()
    {
        QVERIFY(!apply(darkTheme(), QColor()).isValid());
    }

    void imageAgreesWithColourPerPixel_data()
    {
        QTest::addColumn<PageTheme>("theme");
        QTest::newRow("light") << lightTheme();
        QTest::newRow("dark") << darkTheme();
        QTest::newRow("sepia") << sepiaTheme();
        QTest::newRow("high contrast") << highContrastTheme();
    }
    void imageAgreesWithColourPerPixel()
    {
        QFETCH(PageTheme, theme);
        QImage image(256, 96, QImage::Format_RGB32);
        QRandomGenerator rng(7);
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QRgb p = y < 32 ? qRgb(x, x, x)                                     // greys
                    : y < 64       ? QColor::fromHsv(x * 359 / 255, 255, 255).rgb()       // hues
                                   : qRgb(rng.bounded(256), rng.bounded(256), rng.bounded(256));
                image.setPixel(x, y, p);
            }
        }
        const QImage out = apply(theme, image);
        QCOMPARE(out.format(), QImage::Format_ARGB32_Premultiplied);
        QCOMPARE(out.size(), image.size());
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QRgb want = apply(theme, QColor::fromRgb(image.pixel(x, y))).rgba();
                if (out.pixel(x, y) != want)
                    QFAIL(qPrintable(QStringLiteral("pixel %1,%2").arg(x).arg(y)));
            }
        }
    }

    void imageKeepsAlpha()
    {
        QImage image(64, 1, QImage::Format_ARGB32);
        for (int x = 0; x < 64; ++x)
            image.setPixel(x, 0, qRgba(255, 255, 255, x * 4));
        const QImage out = apply(darkTheme(), image);
        for (int x = 0; x < 64; ++x)
            QCOMPARE(qAlpha(out.pixel(x, 0)), x * 4);
        QVERIFY(apply(darkTheme(), QImage()).isNull());
    }

    void findsTheGradientPictureInTwoColumns()
    {
        const auto view = openView("twocol.pdf");
        const QImage page = renderWidth(*view, 0, 350);
        QVERIFY(page.width() >= 345 && page.width() <= 355);
        const QVector<QRectF> regions = pictureRegions(page);
        QVERIFY2(regions.size() == 1, qPrintable(describe(regions)));
        const QRectF r = regions.first();
        QVERIFY(r.right() <= 0.5);

        // twocol.html: A4, 18 mm margins, two columns with a 9 mm gap, the box 38 mm tall and
        // as wide as the left column.
        const QSizeF size = view->pageSize(0);
        const double mm = 72.0 / 25.4;
        const QRectF expectedLeftRight(18 * mm / size.width(), 0, (210.0 - 36.0 - 9.0) / 2 * mm / size.width(), 1);
        QVERIFY2(std::abs(r.left() - expectedLeftRight.left()) < 0.015, qPrintable(describe(regions)));
        QVERIFY2(std::abs(r.right() - expectedLeftRight.right()) < 0.015, qPrintable(describe(regions)));
        QVERIFY2(std::abs(r.height() - 38 * mm / size.height()) < 0.01, qPrintable(describe(regions)));

        // It lies between the paragraph before the picture and the one after it, and covers no
        // word of the page.
        const QVector<RawWord> words = view->words(0);
        QVERIFY(words.size() > 100);
        double above = 0, below = 1;
        for (const RawWord &w : words) {
            const QRectF box(w.box.x() / size.width(), w.box.y() / size.height(), w.box.width() / size.width(),
                             w.box.height() / size.height());
            QVERIFY2(!r.intersects(box.adjusted(0.002, 0.002, -0.002, -0.002)), qPrintable(w.text));
            if (w.text == QLatin1String("numbers."))
                above = box.bottom();
            if (w.text == QLatin1String("Charlie"))
                below = box.top();
        }
        QVERIFY(above > 0 && below < 1);
        QVERIFY(r.top() >= above && r.bottom() <= below);
    }

    void textPagesHaveNoPictures()
    {
        const auto book = openView("book.pdf");
        for (PageIndex p = 0; p < book->pageCount(); ++p) {
            const QVector<QRectF> regions = pictureRegions(renderWidth(*book, p, 350));
            QVERIFY2(regions.isEmpty(), qPrintable(QStringLiteral("book page %1: %2").arg(p).arg(describe(regions))));
        }
        const auto scan = openView("scanned.pdf");
        for (PageIndex p = 0; p < scan->pageCount(); ++p) {
            const QVector<QRectF> regions = pictureRegions(renderWidth(*scan, p, 350));
            QVERIFY2(regions.isEmpty(), qPrintable(QStringLiteral("scan page %1: %2").arg(p).arg(describe(regions))));
        }
    }

    void blankAndEmptyPagesHaveNoPictures()
    {
        QVERIFY(pictureRegions(whitePage()).isEmpty());
        QImage dark = whitePage();
        dark.fill(QColor(0x20, 0x20, 0x20));
        QVERIFY(pictureRegions(dark).isEmpty());
        QVERIFY(pictureRegions(QImage()).isEmpty());
        QVERIFY(pictureRegions(QImage(1, 1, QImage::Format_RGB32)).isEmpty());
    }

    void flatChartIsNotAPicture()
    {
        QImage page = whitePage();
        QPainter p(&page);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor colours[3] = {QColor(0x1f, 0x77, 0xb4), QColor(0xff, 0x7f, 0x0e), QColor(0x2c, 0xa0, 0x2c)};
        // A bar chart with touching bars, an axis and gridlines.
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 9; ++i) {
            p.setBrush(colours[i % 3]);
            const int h = 60 + (i * 37) % 90;
            p.drawRect(QRect(50 + i * 26, 230 - h, 26, h));
        }
        p.setPen(QPen(Qt::black, 1));
        p.drawLine(48, 230, 290, 230);
        p.drawLine(48, 60, 48, 230);
        // A pie chart in the same three colours.
        int angle = 0;
        for (int i = 0; i < 3; ++i) {
            p.setPen(Qt::NoPen);
            p.setBrush(colours[i]);
            const int span = (i == 2 ? 360 * 16 - angle : (100 + 40 * i) * 16);
            p.drawPie(QRect(110, 270, 140, 140), angle, span);
            angle += span;
        }
        p.end();
        const QVector<QRectF> regions = pictureRegions(page);
        QVERIFY2(regions.isEmpty(), qPrintable(describe(regions)));
    }

    void findsAPhoto()
    {
        QImage page = whitePage();
        const QRect photo(60, 90, 220, 150);
        paintPhoto(page, photo, 1);
        const QVector<QRectF> regions = pictureRegions(page);
        QVERIFY2(regions.size() == 1, qPrintable(describe(regions)));
        QVERIFY2(sameRect(regions.first(), normalized(photo, page.size()), 0.02), qPrintable(describe(regions)));
    }

    void findsABlackAndWhitePhoto()
    {
        QImage page = whitePage();
        const QRect photo(50, 260, 240, 160);
        paintPhoto(page, photo, 5, true);
        const QVector<QRectF> regions = pictureRegions(page);
        QVERIFY2(regions.size() == 1, qPrintable(describe(regions)));
        QVERIFY2(sameRect(regions.first(), normalized(photo, page.size()), 0.02), qPrintable(describe(regions)));
    }

    void findsTwoPhotosSeparately()
    {
        QImage page = whitePage();
        const QRect first(40, 50, 270, 120);
        const QRect second(120, 300, 160, 130);
        paintPhoto(page, first, 2);
        paintPhoto(page, second, 3);
        QVector<QRectF> regions = pictureRegions(page);
        QVERIFY2(regions.size() == 2, qPrintable(describe(regions)));
        std::sort(regions.begin(), regions.end(), [](const QRectF &a, const QRectF &b) { return a.top() < b.top(); });
        QVERIFY2(sameRect(regions[0], normalized(first, page.size()), 0.02), qPrintable(describe(regions)));
        QVERIFY2(sameRect(regions[1], normalized(second, page.size()), 0.02), qPrintable(describe(regions)));
    }

    void photoNextToTextIsFoundWithoutTheText()
    {
        // A photo directly under a block of text on a book page.
        const auto book = openView("book.pdf");
        QImage page = renderWidth(*book, 3, 350).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const QRect photo(40, 200, 270, 110);
        paintPhoto(page, photo, 4);
        const QVector<QRectF> regions = pictureRegions(page);
        QVERIFY2(regions.size() == 1, qPrintable(describe(regions)));
        QVERIFY2(sameRect(regions.first(), normalized(photo, page.size()), 0.02), qPrintable(describe(regions)));
    }

    void isFastOnALowResolutionPage()
    {
        const auto view = openView("twocol.pdf");
        const QImage page = renderWidth(*view, 0, 350);
        QVector<qint64> times;
        for (int i = 0; i < 30; ++i) {
            QElapsedTimer timer;
            timer.start();
            const QVector<QRectF> regions = pictureRegions(page);
            times.append(timer.nsecsElapsed());
            QCOMPARE(regions.size(), 1);
        }
        std::sort(times.begin(), times.end());
        const double median = times[times.size() / 2] / 1e6;
        const double worst = times.last() / 1e6;
        qInfo("pictureRegions on a %dx%d page: median %.3f ms, worst %.3f ms over %lld runs", page.width(),
              page.height(), median, worst, qint64(times.size()));
        QVERIFY(median < 5.0);
    }
};

QTEST_GUILESS_MAIN(RecolorTest)
#include "tst_recolor.moc"
