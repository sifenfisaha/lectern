// SPDX-License-Identifier: GPL-3.0-or-later
#include "recolor/recolor.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lectern::recolor {

PageTheme lightTheme()
{
    return {};
}

PageTheme darkTheme()
{
    return {QColor(0x16, 0x18, 0x1d), QColor(0xd9, 0xdc, 0xe3), 1.0, 1.0, 0.0, 0.88};
}

PageTheme sepiaTheme()
{
    return {QColor(0xf4, 0xec, 0xd8), QColor(0x5b, 0x46, 0x36), 1.0, 1.0, 0.0, 1.0};
}

PageTheme highContrastTheme()
{
    return {Qt::black, Qt::white, 1.0, 1.0, 1.0, 1.0};
}

namespace {

// Single precision and GLSL's definitions of mix, smoothstep and clamp, so the CPU result is the
// shader's result.
float mix(float x, float y, float a)
{
    return x * (1.0f - a) + y * a;
}

float smoothstep(float edge0, float edge1, float x)
{
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

QColor tint(const PageTheme &theme, const QColor &color)
{
    float rgb[3];
    float alpha;
    color.toRgb().getRgbF(&rgb[0], &rgb[1], &rgb[2], &alpha);
    float paper[3];
    float ink[3];
    theme.paper.toRgb().getRgbF(&paper[0], &paper[1], &paper[2]);
    theme.ink.toRgb().getRgbF(&ink[0], &ink[1], &ink[2]);
    const float amount = float(theme.amount);
    const float chroma = float(theme.chroma);
    const float contrast = float(theme.contrast);

    const float y = 0.2126f * rgb[0] + 0.7152f * rgb[1] + 0.0722f * rgb[2];
    const float yc = mix(y, smoothstep(0.25f, 0.75f, y), contrast);
    float result[3];
    for (int i = 0; i < 3; ++i) {
        const float grey = mix(ink[i], paper[i], yc);
        const float out = std::clamp(grey + (rgb[i] - y) * chroma, 0.0f, 1.0f);
        result[i] = mix(rgb[i], out, amount);
    }
    return QColor::fromRgbF(result[0], result[1], result[2], alpha);
}

} // namespace

QColor apply(const PageTheme &theme, const QColor &color)
{
    if (!color.isValid())
        return color;
    return tint(theme, color);
}

QImage apply(const PageTheme &theme, const QImage &image)
{
    if (image.isNull())
        return {};
    QImage out = image.convertToFormat(QImage::Format_ARGB32);

    // Pages repeat few colours, so a small direct-mapped cache skips most of the float work.
    // Each miss goes through the colour overload, which keeps the two overloads identical.
    struct Entry {
        QRgb key;
        QRgb value;
        bool used;
    };
    std::vector<Entry> cache(4096, Entry{0, 0, false});
    for (int y = 0; y < out.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const QRgb px = line[x];
            Entry &e = cache[(px ^ (px >> 12) ^ (px >> 24)) & 4095];
            if (!e.used || e.key != px)
                e = {px, tint(theme, QColor::fromRgba(px)).rgba(), true};
            line[x] = e.value;
        }
    }
    return out.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

namespace {

// Picture detection works on a grid of small cells. A picture is a block of cells that are
// almost entirely covered by non-paper pixels; text always leaves paper between its lines, so it
// never forms such a block at the resolution this runs on.
constexpr int kCell = 4;
constexpr double kSolidCell = 0.85;     // share of a cell's pixels that differ from paper
constexpr double kSolidRegion = 0.85;   // the same, over a whole candidate region
constexpr double kMinArea = 0.015;      // share of the page
constexpr int kPaperTolerance = 40;     // per channel, 0..255
constexpr int kTopBins = 4;             // a flat graphic puts almost all pixels in a few colours
constexpr double kMaxTopBinShare = 0.6;

int bin(QRgb p)
{
    return ((qRed(p) >> 3) << 10) | ((qGreen(p) >> 3) << 5) | (qBlue(p) >> 3);
}

struct Raster {
    int width = 0;
    int height = 0;
    std::vector<QRgb> pixels;
    std::vector<uint8_t> ink; // 1 where the pixel differs from the paper colour

    QRgb at(int x, int y) const { return pixels[size_t(y) * width + x]; }
    bool isInk(int x, int y) const { return ink[size_t(y) * width + x]; }

    int inkInRow(int y, int left, int right) const
    {
        int n = 0;
        for (int x = left; x < right; ++x)
            n += ink[size_t(y) * width + x];
        return n;
    }
    int inkInColumn(int x, int top, int bottom) const
    {
        int n = 0;
        for (int y = top; y < bottom; ++y)
            n += ink[size_t(y) * width + x];
        return n;
    }
};

Raster prepare(const QImage &page, std::vector<uint32_t> &histogram)
{
    const QImage img = page.convertToFormat(QImage::Format_RGB32);
    Raster r;
    r.width = img.width();
    r.height = img.height();
    r.pixels.resize(size_t(r.width) * r.height);
    std::fill(histogram.begin(), histogram.end(), 0);
    for (int y = 0; y < r.height; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        std::copy(line, line + r.width, r.pixels.begin() + ptrdiff_t(y) * r.width);
        for (int x = 0; x < r.width; ++x)
            ++histogram[bin(line[x])];
    }
    const int mode = int(std::max_element(histogram.begin(), histogram.end()) - histogram.begin());
    const int pr = ((mode >> 10) << 3) + 4;
    const int pg = (((mode >> 5) & 31) << 3) + 4;
    const int pb = ((mode & 31) << 3) + 4;

    r.ink.resize(r.pixels.size());
    for (size_t i = 0; i < r.pixels.size(); ++i) {
        const QRgb p = r.pixels[i];
        r.ink[i] = std::abs(qRed(p) - pr) > kPaperTolerance || std::abs(qGreen(p) - pg) > kPaperTolerance
                || std::abs(qBlue(p) - pb) > kPaperTolerance;
    }
    return r;
}

// Moves each edge of `rect` (pixels, exclusive right and bottom) to where the ink coverage of
// the row or column falls to half. Starts from a cell-aligned box, so it moves at most a cell.
QRect snapToEdges(const Raster &r, QRect rect)
{
    int left = rect.left();
    int top = rect.top();
    int right = rect.left() + rect.width();
    int bottom = rect.top() + rect.height();
    auto rowFull = [&](int y) { return 2 * r.inkInRow(y, left, right) >= right - left; };
    auto colFull = [&](int x) { return 2 * r.inkInColumn(x, top, bottom) >= bottom - top; };

    for (int i = 0; i < kCell && bottom - top > 1 && !rowFull(top); ++i) ++top;
    for (int i = 0; i < kCell && bottom - top > 1 && !rowFull(bottom - 1); ++i) --bottom;
    for (int i = 0; i < kCell && right - left > 1 && !colFull(left); ++i) ++left;
    for (int i = 0; i < kCell && right - left > 1 && !colFull(right - 1); ++i) --right;
    for (int i = 0; i < kCell && top > 0 && rowFull(top - 1); ++i) --top;
    for (int i = 0; i < kCell && bottom < r.height && rowFull(bottom); ++i) ++bottom;
    for (int i = 0; i < kCell && left > 0 && colFull(left - 1); ++i) --left;
    for (int i = 0; i < kCell && right < r.width && colFull(right); ++i) ++right;
    return QRect(left, top, right - left, bottom - top);
}

bool looksLikePicture(const Raster &r, const QRect &rect, std::vector<uint32_t> &histogram)
{
    const qint64 area = qint64(rect.width()) * rect.height();
    if (area < kMinArea * r.width * r.height)
        return false;

    std::fill(histogram.begin(), histogram.end(), 0);
    qint64 ink = 0;
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        for (int x = rect.left(); x <= rect.right(); ++x) {
            if (r.isInk(x, y)) {
                ++ink;
                ++histogram[bin(r.at(x, y))];
            }
        }
    }
    if (ink < kSolidRegion * area)
        return false;

    std::array<uint32_t, kTopBins> top{};
    for (uint32_t count : histogram) {
        if (count > top.back()) {
            top.back() = count;
            std::sort(top.begin(), top.end(), std::greater<>());
        }
    }
    qint64 topSum = 0;
    for (uint32_t count : top)
        topSum += count;
    return topSum <= kMaxTopBinShare * ink;
}

} // namespace

QVector<QRectF> pictureRegions(const QImage &lowResPage)
{
    if (lowResPage.width() < kCell || lowResPage.height() < kCell)
        return {};

    std::vector<uint32_t> histogram(1 << 15);
    const Raster r = prepare(lowResPage, histogram);

    const int cols = (r.width + kCell - 1) / kCell;
    const int rows = (r.height + kCell - 1) / kCell;
    std::vector<uint8_t> solid(size_t(cols) * rows);
    for (int cy = 0; cy < rows; ++cy) {
        for (int cx = 0; cx < cols; ++cx) {
            const int x0 = cx * kCell;
            const int y0 = cy * kCell;
            const int x1 = std::min(x0 + kCell, r.width);
            const int y1 = std::min(y0 + kCell, r.height);
            int ink = 0;
            for (int y = y0; y < y1; ++y)
                ink += r.inkInRow(y, x0, x1);
            solid[size_t(cy) * cols + cx] = ink >= kSolidCell * (x1 - x0) * (y1 - y0);
        }
    }

    QVector<QRectF> regions;
    std::vector<int> stack;
    for (int start = 0; start < cols * rows; ++start) {
        if (!solid[start])
            continue;
        int minX = cols, minY = rows, maxX = -1, maxY = -1;
        solid[start] = 0;
        stack.assign(1, start);
        while (!stack.empty()) {
            const int c = stack.back();
            stack.pop_back();
            const int cx = c % cols;
            const int cy = c / cols;
            minX = std::min(minX, cx);
            maxX = std::max(maxX, cx);
            minY = std::min(minY, cy);
            maxY = std::max(maxY, cy);
            const int next[4] = {cx > 0 ? c - 1 : -1, cx + 1 < cols ? c + 1 : -1, cy > 0 ? c - cols : -1,
                                 cy + 1 < rows ? c + cols : -1};
            for (int n : next) {
                if (n >= 0 && solid[n]) {
                    solid[n] = 0;
                    stack.push_back(n);
                }
            }
        }
        const QRect cells(minX * kCell, minY * kCell, (maxX - minX + 1) * kCell, (maxY - minY + 1) * kCell);
        const QRect rect = snapToEdges(r, cells.intersected(QRect(0, 0, r.width, r.height)));
        if (looksLikePicture(r, rect, histogram)) {
            regions.append(QRectF(double(rect.x()) / r.width, double(rect.y()) / r.height,
                                  double(rect.width()) / r.width, double(rect.height()) / r.height));
        }
    }
    return regions;
}

} // namespace lectern::recolor
