// SPDX-License-Identifier: GPL-3.0-or-later
// Page colour themes. The GPU does the recolouring in src/app/shaders/recolor.frag; this module
// is the same arithmetic on the CPU (for colours the app draws itself, and for tests), plus the
// detection of pictures that a dark theme must leave alone.
#pragma once

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QVector>

namespace lectern::recolor {

/// How a page is tinted.
///
/// For a pixel with gamma-encoded rgb in [0,1]:
///   y      = 0.2126 r + 0.7152 g + 0.0722 b
///   yc     = mix(y, smoothstep(0.25, 0.75, y), contrast)
///   grey   = mix(ink, paper, yc)                     per channel
///   out    = clamp(grey + (rgb - y) * chroma, 0, 1)
///   result = mix(rgb, out, amount)
/// White paper becomes `paper`, black ink becomes `ink`, and a colour keeps its hue while its
/// lightness follows the grey axis. Alpha is unchanged.
struct PageTheme {
    QColor paper = Qt::white;
    QColor ink = Qt::black;
    double amount = 0.0;   ///< 0 leaves the page as it is, 1 applies the theme fully.
    double chroma = 1.0;   ///< How much colour survives.
    double contrast = 0.0; ///< 0 keeps the tone curve, 1 pushes greys towards paper or ink.
    double pictureDim = 1.0; ///< Brightness of protected pictures, 1 = unchanged.
};

PageTheme lightTheme();
PageTheme darkTheme();
PageTheme sepiaTheme();
PageTheme highContrastTheme();

/// Applies the formula above to one colour.
QColor apply(const PageTheme &theme, const QColor &color);

/// Applies the formula above to every pixel. Returns Format_ARGB32_Premultiplied.
QImage apply(const PageTheme &theme, const QImage &image);

/// Finds the parts of a page raster that look like photographs or smooth-shaded artwork, as
/// rects normalized to [0,1] of the page. A dark theme draws these regions unchanged.
///
/// A region counts as a picture when it is large enough to matter (at least about 1.5% of the
/// page), holds many distinct mid-tones or saturated colours, and is not text: a scanned text
/// page, a table, and a chart drawn in a few flat colours are not pictures and get recoloured
/// with the rest of the page. `lowResPage` is a whole page about 300 to 400 pixels wide.
QVector<QRectF> pictureRegions(const QImage &lowResPage);

} // namespace lectern::recolor
