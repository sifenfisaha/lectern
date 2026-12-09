// SPDX-License-Identifier: GPL-3.0-or-later
#include "ocr/ocr.h"

#include <QDir>
#include <QFileInfo>
#include <QPainter>

#include <tesseract/baseapi.h>
#include <tesseract/resultiterator.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <map>
#include <memory>

namespace lectern::ocr {

namespace {

constexpr float kMinConfidence = 30.0f;

// The data directory is resolved here and passed to Tesseract explicitly, so the list of
// languages and the engine that loads them always look in the same place.
QString tessdataDir()
{
    QStringList candidates;
    const QString env = qEnvironmentVariable("TESSDATA_PREFIX");
    if (!env.isEmpty())
        candidates << env << env + QStringLiteral("/tessdata");
    const QString prefix = QStringLiteral(LECTERN_TESSERACT_PREFIX);
    candidates << prefix + QStringLiteral("/share/tessdata") << prefix + QStringLiteral("/share/tesseract-ocr/5/tessdata")
               << prefix + QStringLiteral("/share/tesseract-ocr/tessdata");
    for (const QString &dir : candidates) {
        if (!QDir(dir).entryList({QStringLiteral("*.traineddata")}, QDir::Files).isEmpty())
            return QDir(dir).absolutePath();
    }
    return {};
}

// TessBaseAPI is not thread-safe and takes long to initialise, so each thread keeps one
// instance per language for its lifetime.
std::expected<tesseract::TessBaseAPI *, QString> engineFor(const QString &dir, const QString &language)
{
    thread_local std::map<QString, std::unique_ptr<tesseract::TessBaseAPI>> engines;
    std::unique_ptr<tesseract::TessBaseAPI> &engine = engines[language];
    if (!engine) {
        auto api = std::make_unique<tesseract::TessBaseAPI>();
        if (api->Init(dir.toLocal8Bit().constData(), language.toUtf8().constData(), tesseract::OEM_DEFAULT) != 0) {
            engines.erase(language);
            return std::unexpected(QStringLiteral("Could not load the OCR data for \"%1\".").arg(language));
        }
        api->SetPageSegMode(tesseract::PSM_AUTO);
        engine = std::move(api);
    }
    return engine.get();
}

QImage opaqueGrey(const QImage &image)
{
    if (!image.hasAlphaChannel())
        return image.convertToFormat(QImage::Format_Grayscale8);
    QImage flat(image.size(), QImage::Format_RGB32);
    flat.fill(Qt::white);
    QPainter(&flat).drawImage(0, 0, image);
    return flat.convertToFormat(QImage::Format_Grayscale8);
}

struct Box {
    int left = 0, top = 0, right = 0, bottom = 0;
};

Box boxAt(const tesseract::ResultIterator &it, tesseract::PageIteratorLevel level)
{
    Box b;
    it.BoundingBox(level, &b.left, &b.top, &b.right, &b.bottom);
    return b;
}

QString textAt(const tesseract::ResultIterator &it, tesseract::PageIteratorLevel level)
{
    const std::unique_ptr<char[]> text(it.GetUTF8Text(level));
    return text ? QString::fromUtf8(text.get()) : QString();
}

struct Symbol {
    QString text;
    Box box;
};

// One word as Tesseract reports it, in pixels. Word and character boxes take their height from
// the text line, as PDF text boxes do, so every word on a line shares a top and a baseline.
struct PixelWord {
    QString text;
    float confidence = 0;
    Box box;
    Box line;
    QVector<Symbol> symbols;
    bool spaceAfter = false;
};

// Splits [left, right) evenly into `count` boxes.
void splitEvenly(QVector<QRectF> &out, double left, double right, double top, double bottom, qsizetype count)
{
    const double step = (right - left) / double(count);
    for (qsizetype i = 0; i < count; ++i)
        out.append(QRectF(left + step * double(i), top, step, bottom - top));
}

RawWord toPoints(const PixelWord &w, double sx, double sy)
{
    RawWord word;
    word.text = w.text;
    word.spaceAfter = w.spaceAfter;
    const double top = w.line.top * sy;
    const double bottom = w.line.bottom * sy;
    word.box = QRectF(QPointF(w.box.left * sx, top), QPointF(w.box.right * sx, bottom));

    QString joined;
    for (const Symbol &s : w.symbols)
        joined += s.text;
    if (joined == w.text) {
        for (const Symbol &s : w.symbols)
            splitEvenly(word.charBoxes, s.box.left * sx, s.box.right * sx, top, bottom, s.text.size());
    } else {
        splitEvenly(word.charBoxes, word.box.left(), word.box.right(), top, bottom, w.text.size());
    }
    return word;
}

QVector<PixelWord> readWords(tesseract::ResultIterator &it)
{
    using tesseract::RIL_SYMBOL;
    using tesseract::RIL_TEXTLINE;
    using tesseract::RIL_WORD;

    QVector<PixelWord> words;
    it.Begin();
    if (it.Empty(RIL_SYMBOL))
        return words;
    do {
        if (it.IsAtBeginningOf(RIL_WORD)) {
            if (!words.isEmpty())
                words.last().spaceAfter = !it.IsAtBeginningOf(RIL_TEXTLINE);
            PixelWord w;
            w.text = textAt(it, RIL_WORD);
            w.confidence = it.Confidence(RIL_WORD);
            w.box = boxAt(it, RIL_WORD);
            w.line = boxAt(it, RIL_TEXTLINE);
            words.append(w);
        }
        words.last().symbols.append({textAt(it, RIL_SYMBOL), boxAt(it, RIL_SYMBOL)});
    } while (it.Next(RIL_SYMBOL));
    return words;
}

} // namespace

QStringList languages()
{
    const QString dir = tessdataDir();
    if (dir.isEmpty())
        return {};
    QStringList codes;
    for (const QFileInfo &file : QDir(dir).entryInfoList({QStringLiteral("*.traineddata")}, QDir::Files, QDir::Name)) {
        if (file.completeBaseName() != QLatin1String("osd"))
            codes << file.completeBaseName();
    }
    return codes;
}

bool isAvailable()
{
    return !languages().isEmpty();
}

std::expected<QVector<RawWord>, QString> recognize(const QImage &page, const QSizeF &pageSize, const QString &language)
{
    if (page.isNull())
        return std::unexpected(QStringLiteral("The page image is empty."));
    if (pageSize.isEmpty())
        return std::unexpected(QStringLiteral("The page size is empty."));
    const QStringList installed = languages();
    if (installed.isEmpty())
        return std::unexpected(QStringLiteral("No OCR language is installed."));
    // Tesseract combines languages with '+', as in "eng+deu".
    if (language.isEmpty())
        return std::unexpected(QStringLiteral("No OCR language was given."));
    for (const QString &code : language.split(QLatin1Char('+'))) {
        if (!installed.contains(code))
            return std::unexpected(QStringLiteral("\"%1\" is not an installed OCR language.").arg(code));
    }

    const auto engine = engineFor(tessdataDir(), language);
    if (!engine)
        return std::unexpected(engine.error());
    tesseract::TessBaseAPI &api = **engine;

    const QImage grey = opaqueGrey(page);
    api.SetImage(grey.constBits(), grey.width(), grey.height(), 1, int(grey.bytesPerLine()));
    api.SetSourceResolution(qRound(grey.width() / (pageSize.width() / 72.0)));
    const bool ok = api.Recognize(nullptr) == 0;
    std::unique_ptr<tesseract::ResultIterator> it(ok ? api.GetIterator() : nullptr);
    const QVector<PixelWord> found = it ? readWords(*it) : QVector<PixelWord>();
    it.reset();
    api.Clear();
    if (!ok)
        return std::unexpected(QStringLiteral("Text recognition failed."));

    const double sx = pageSize.width() / grey.width();
    const double sy = pageSize.height() / grey.height();
    QVector<RawWord> words;
    for (const PixelWord &w : found) {
        if (w.confidence >= kMinConfidence && !w.text.trimmed().isEmpty())
            words.append(toPoints(w, sx, sy));
    }
    return words;
}

bool needsOcr(const QVector<RawWord> &nativeWords, const QImage &lowResPage)
{
    if (nativeWords.size() >= 4 || lowResPage.isNull())
        return false;
    // Content is anything clearly darker or lighter than the sheet, which is the most common
    // grey level. A blank scan with a little noise stays below the share.
    const QImage grey = opaqueGrey(lowResPage);
    std::array<qint64, 256> histogram{};
    for (int y = 0; y < grey.height(); ++y) {
        const uchar *line = grey.constScanLine(y);
        for (int x = 0; x < grey.width(); ++x)
            ++histogram[line[x]];
    }
    const int sheet = int(std::max_element(histogram.begin(), histogram.end()) - histogram.begin());
    qint64 content = 0;
    for (int v = 0; v < 256; ++v) {
        if (std::abs(v - sheet) > 64)
            content += histogram[v];
    }
    return content > 0.002 * grey.width() * grey.height();
}

} // namespace lectern::ocr
