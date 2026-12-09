// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/thumbnails.h"

#include "core/render_service.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

#include <atomic>
#include <memory>

namespace lectern {

namespace {

class Response : public QQuickImageResponse {
public:
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_image.isNull() ? QStringLiteral("no thumbnail for this file") : QString(); }
    void finish(const QImage &image)
    {
        m_image = image;
        emit finished();
    }

private:
    QImage m_image;
};

// Ends a request when its job goes away without having run: the file is gone or locked, or the
// workers have shut down. An image left waiting would show as loading for ever.
struct Completion {
    explicit Completion(Response *response) : response(response) {}
    ~Completion()
    {
        if (!done)
            response->finish({});
    }
    void finish(const QImage &image)
    {
        done = true;
        response->finish(image);
    }
    Response *response;
    bool done = false;
};

// Thumbnail jobs open files under their own keys, apart from the keys of open documents.
std::atomic<quint64> nextKey{quint64(1) << 40};

QString cacheFile(const QString &path, int page, int width)
{
    const QFileInfo info(path);
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(info.absoluteFilePath().toUtf8());
    hash.addData(QByteArray::number(info.size()));
    hash.addData(QByteArray::number(info.lastModified().toMSecsSinceEpoch()));
    hash.addData(QByteArray::number(page));
    hash.addData(QByteArray::number(width));
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/thumbnails/")
           + QString::fromLatin1(hash.result().toHex()) + QStringLiteral(".jpg");
}

} // namespace

QString ThumbnailProvider::url(const QString &path, int page)
{
    // One call for both: a second arg() would also replace the "%2" of every "%2F" in the path.
    return QStringLiteral("image://thumbnails/%1?page=%2")
        .arg(QString::fromLatin1(QUrl::toPercentEncoding(path)), QString::number(page));
}

QQuickImageResponse *ThumbnailProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    auto *response = new Response;
    const int mark = int(id.lastIndexOf(QLatin1Char('?')));
    const QString path = QUrl::fromPercentEncoding(id.left(mark < 0 ? id.size() : mark).toLatin1());
    const int page = mark < 0 ? 0 : QUrlQuery(id.mid(mark + 1)).queryItemValue(QStringLiteral("page")).toInt();
    const int width = std::clamp(requestedSize.width() > 0 ? requestedSize.width() : 240, 48, 1024);

    const QString cached = cacheFile(path, page, width);
    if (QImage image(cached); !image.isNull()) {
        // finished() must come after this function returns.
        QMetaObject::invokeMethod(response, [response, image] { response->finish(image); }, Qt::QueuedConnection);
        return response;
    }

    const DocRef document{nextKey++, 0, path, {}};
    const auto completion = std::make_shared<Completion>(response);
    RenderService::instance()->post(document, RenderService::Priority::Background,
                                    [completion, page, width, cached, key = document.key](pdf::View &view, const std::function<bool()> &) {
        QImage image;
        const QSizeF size = view.pageSize(page);
        if (size.width() > 0) {
            image = view.render(page, width / size.width());
            if (!image.isNull()) {
                QDir().mkpath(QFileInfo(cached).absolutePath());
                image.save(cached, "JPG", 88);
            }
        }
        completion->finish(image);
        RenderService::instance()->forget(key);
    });
    return response;
}

} // namespace lectern
