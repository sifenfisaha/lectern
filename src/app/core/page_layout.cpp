// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/page_layout.h"

#include <algorithm>

namespace lectern {

void PageLayout::setPageSizes(const QVector<QSizeF> &sizesInPoints)
{
    m_sizes = sizesInPoints;
    m_largest = QSizeF(0, 0);
    for (const QSizeF &size : m_sizes)
        m_largest = m_largest.expandedTo(size);
}

void PageLayout::update(ViewMode mode, double scale, const QSizeF &viewport, PageIndex singlePage)
{
    m_mode = mode;
    m_scale = scale;
    m_viewport = viewport;
    m_singlePage = std::clamp(singlePage, 0, std::max(0, pageCount() - 1));
    m_rowTop.clear();

    if (m_sizes.isEmpty()) {
        m_contentSize = viewport;
        m_canvasWidth = viewport.width();
        return;
    }

    if (mode == ViewMode::Single) {
        const QSizeF page = m_sizes.at(m_singlePage) * scale;
        m_canvasWidth = std::max(viewport.width(), page.width() + 2 * kMargin);
        const double height = std::max(viewport.height(), page.height() + 2 * kMargin);
        m_contentSize = QSizeF(m_canvasWidth, height);
        return;
    }

    const int cols = columns();
    const double rowWidth = cols * m_largest.width() * scale + (cols - 1) * kGap;
    m_canvasWidth = std::max(viewport.width(), rowWidth + 2 * kMargin);

    const int rows = (pageCount() + cols - 1) / cols;
    m_rowTop.reserve(rows + 1);
    double y = kMargin;
    for (int row = 0; row < rows; ++row) {
        m_rowTop.append(y);
        double rowHeight = 0.0;
        for (int col = 0; col < cols && row * cols + col < pageCount(); ++col)
            rowHeight = std::max(rowHeight, m_sizes.at(row * cols + col).height() * scale);
        y += rowHeight + kGap;
    }
    m_rowTop.append(y - kGap);
    m_contentSize = QSizeF(m_canvasWidth, std::max(viewport.height(), y - kGap + kMargin));
}

QRectF PageLayout::pageRect(PageIndex page) const
{
    if (page < 0 || page >= pageCount())
        return {};
    const QSizeF size = m_sizes.at(page) * m_scale;

    if (m_mode == ViewMode::Single) {
        if (page != m_singlePage)
            return {};
        return QRectF(QPointF((m_contentSize.width() - size.width()) / 2.0,
                              std::max(kMargin, (m_contentSize.height() - size.height()) / 2.0)),
                      size);
    }

    const int cols = columns();
    const int row = page / cols;
    const int col = page % cols;
    const double rowHeight = m_rowTop.at(row + 1) - m_rowTop.at(row) - (row + 1 < m_rowTop.size() - 1 ? kGap : 0.0);
    const double cellWidth = m_largest.width() * m_scale;
    const double rowWidth = cols * cellWidth + (cols - 1) * kGap;
    const double left = (m_canvasWidth - rowWidth) / 2.0 + col * (cellWidth + kGap);

    // In a grid the left page hugs the gutter from the left and the right page from the right,
    // like facing pages of a book. A single column is centred.
    double x = left + (cellWidth - size.width()) / 2.0;
    if (cols == 2)
        x = col == 0 ? left + cellWidth - size.width() : left;
    const double y = m_rowTop.at(row) + (rowHeight - size.height()) / 2.0;
    return QRectF(QPointF(x, y), size);
}

int PageLayout::rowOf(PageIndex page) const
{
    return page / columns();
}

std::pair<PageIndex, PageIndex> PageLayout::pagesIn(const QRectF &area) const
{
    if (m_sizes.isEmpty())
        return {0, -1};
    if (m_mode == ViewMode::Single)
        return pageRect(m_singlePage).intersects(area) ? std::pair(m_singlePage, m_singlePage) : std::pair(0, -1);

    const int rows = int(m_rowTop.size()) - 1;
    // The first row whose bottom reaches into the area.
    auto firstIt = std::upper_bound(m_rowTop.begin(), m_rowTop.end() - 1, area.top());
    int firstRow = std::max(0, int(firstIt - m_rowTop.begin()) - 1);
    auto lastIt = std::lower_bound(m_rowTop.begin(), m_rowTop.end() - 1, area.bottom());
    int lastRow = std::min(rows - 1, int(lastIt - m_rowTop.begin()) - 1);
    if (lastRow < firstRow)
        return {0, -1};

    const int cols = columns();
    return {firstRow * cols, std::min(pageCount() - 1, lastRow * cols + cols - 1)};
}

PageIndex PageLayout::pageAt(const QPointF &point) const
{
    if (m_sizes.isEmpty())
        return -1;
    if (m_mode == ViewMode::Single)
        return m_singlePage;

    const int rows = int(m_rowTop.size()) - 1;
    auto it = std::upper_bound(m_rowTop.begin(), m_rowTop.end() - 1, point.y());
    const int row = std::clamp(int(it - m_rowTop.begin()) - 1, 0, rows - 1);
    const int cols = columns();
    PageIndex best = row * cols;
    if (cols == 2 && best + 1 < pageCount() && point.x() > m_canvasWidth / 2.0)
        ++best;
    return best;
}

double PageLayout::fitScale(ZoomMode zoomMode, ViewMode mode, const QSizeF &viewport, PageIndex page) const
{
    if (m_sizes.isEmpty() || viewport.isEmpty())
        return 1.0;

    const int cols = mode == ViewMode::Grid ? 2 : 1;
    const int rowsShown = mode == ViewMode::Grid ? 2 : 1;
    const QSizeF reference = mode == ViewMode::Continuous || mode == ViewMode::Grid
                                 ? QSizeF(m_largest.width(), m_sizes.value(page, m_largest).height())
                                 : m_sizes.value(page, m_largest);

    const double byWidth = (viewport.width() - 2 * kMargin - (cols - 1) * kGap) / (cols * reference.width());
    // The grid leaves a whole gap under its second row, so the third row starts off screen.
    const double spare = mode == ViewMode::Grid ? kMargin + rowsShown * kGap : 2 * kMargin;
    const double byHeight = (viewport.height() - spare) / (rowsShown * reference.height());
    if (zoomMode == ZoomMode::FitWidth)
        return std::max(0.05, byWidth);
    return std::max(0.05, std::min(byWidth, byHeight));
}

} // namespace lectern
