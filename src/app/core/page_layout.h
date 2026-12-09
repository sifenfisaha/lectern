// SPDX-License-Identifier: GPL-3.0-or-later
// Where each page sits on the scrollable canvas. Pure geometry: no rendering, no Qt Quick.
//
// Canvas coordinates are logical pixels at the current zoom, origin at the canvas top-left.
#pragma once

#include "base/types.h"

#include <QObject>
#include <QtQml/qqmlregistration.h>

namespace lectern {

namespace ViewModes {
Q_NAMESPACE
QML_ELEMENT
enum class ViewMode {
    Single,     ///< One page at a time.
    Continuous, ///< All pages in one column.
    Grid,       ///< Two columns; fitting shows four pages (2x2).
};
Q_ENUM_NS(ViewMode)

enum class ZoomMode { Custom, FitWidth, FitPage };
Q_ENUM_NS(ZoomMode)
} // namespace ViewModes
using ViewModes::ViewMode;
using ViewModes::ZoomMode;

class PageLayout {
public:
    static constexpr double kGap = 14.0;    ///< Space between neighbouring pages.
    static constexpr double kMargin = 18.0; ///< Space around the whole canvas.

    void setPageSizes(const QVector<QSizeF> &sizesInPoints);
    /// Recomputes every page rect. `scale` is logical pixels per point. In Single mode only
    /// `singlePage` is laid out.
    void update(ViewMode mode, double scale, const QSizeF &viewport, PageIndex singlePage = 0);

    int pageCount() const { return int(m_sizes.size()); }
    ViewMode mode() const { return m_mode; }
    double scale() const { return m_scale; }
    QSizeF contentSize() const { return m_contentSize; }
    QSizeF pageSizePoints(PageIndex page) const { return m_sizes.value(page); }

    /// The rect of a page on the canvas. Null for a page that is not laid out.
    QRectF pageRect(PageIndex page) const;
    /// First and last page that intersect `area`, or {0, -1} when none does.
    std::pair<PageIndex, PageIndex> pagesIn(const QRectF &area) const;
    /// The page under `point`, or the nearest one. -1 for an empty document.
    PageIndex pageAt(const QPointF &point) const;

    /// The scale at which the pages fit the viewport's width, or a whole page (a whole 2x2
    /// block in Grid mode) fits the viewport.
    double fitScale(ZoomMode zoomMode, ViewMode mode, const QSizeF &viewport, PageIndex page) const;

private:
    int columns() const { return m_mode == ViewMode::Grid ? 2 : 1; }
    int rowOf(PageIndex page) const;

    QVector<QSizeF> m_sizes;
    QSizeF m_largest; ///< Widest width and tallest height of any page, in points.
    ViewMode m_mode = ViewMode::Continuous;
    double m_scale = 1.0;
    PageIndex m_singlePage = 0;
    QSizeF m_viewport;
    QSizeF m_contentSize;
    QVector<double> m_rowTop;    ///< Canvas y of each row, plus one final entry for the bottom.
    double m_canvasWidth = 0.0;
};

} // namespace lectern
