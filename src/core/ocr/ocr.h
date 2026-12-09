// SPDX-License-Identifier: GPL-3.0-or-later
// Reads the words off page images, for PDFs that are scans without a text layer. Tesseract.
#pragma once

#include "base/types.h"

#include <QImage>

#include <expected>

namespace lectern::ocr {

/// True when the OCR engine and at least one language are installed.
bool isAvailable();
/// Installed language codes, such as "eng". Never includes "osd".
QStringList languages();

/// Recognizes the words on `page`, a raster of a whole page (about 200 to 300 dpi reads best).
/// Returns each word with its box and per-character boxes in page points, given that the image
/// spans a page of `pageSize` points. Words the engine is less than 30% sure of are dropped.
/// Safe to call from several threads at once.
std::expected<QVector<RawWord>, QString> recognize(const QImage &page, const QSizeF &pageSize,
                                                   const QString &language = QStringLiteral("eng"));

/// True when a page should be scanned: it has almost no text of its own (fewer than 4 words)
/// but its raster shows content rather than a blank sheet.
bool needsOcr(const QVector<RawWord> &nativeWords, const QImage &lowResPage);

} // namespace lectern::ocr
