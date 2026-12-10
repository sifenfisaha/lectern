// SPDX-License-Identifier: GPL-3.0-or-later
#include "base/types.h"

#include <algorithm>

namespace lectern {

QString clipped(const QString &text, qsizetype limit)
{
    if (text.size() <= limit)
        return text;
    qsizetype end = std::max<qsizetype>(limit, 0);
    if (end > 0 && text.at(end - 1).isHighSurrogate())
        --end;
    return text.first(end) + u'…';
}

QRectF Annotation::bounds() const
{
    QRectF united;
    auto add = [&united](const QRectF &r) { united = united.isNull() ? r : united.united(r); };

    for (const QRectF &r : rects)
        add(r);
    const double half = strokeWidth / 2.0;
    for (const auto &stroke : strokes) {
        for (const QPointF &p : stroke)
            add(QRectF(p.x() - half, p.y() - half, strokeWidth, strokeWidth));
    }
    if (kind == AnnotationKind::Note)
        add(QRectF(position, QSizeF(kNoteIconSize, kNoteIconSize)));
    return united;
}

} // namespace lectern
