// SPDX-License-Identifier: GPL-3.0-or-later
// Small pictures of pages for the library and the sidebar, as a QML image source:
//
//   Image { source: App.thumbnail(path, 0); sourceSize.width: 240 }
//
// Pictures are rendered on the render workers and kept in the cache folder.
#pragma once

#include <QQuickAsyncImageProvider>

namespace lectern {

class ThumbnailProvider : public QQuickAsyncImageProvider {
public:
    /// The image source of a page of a file, for an Image item.
    static QString url(const QString &path, int page);
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};

} // namespace lectern
