// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/offline.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <atomic>

namespace lectern {
namespace {

std::atomic<int> g_refused{0};

/// A reply that has failed already. No name is looked up and nothing is sent.
class RefusedReply : public QNetworkReply {
public:
    RefusedReply(QNetworkAccessManager::Operation operation, const QNetworkRequest &request, QObject *parent)
        : QNetworkReply(parent)
    {
        setOperation(operation);
        setRequest(request);
        setUrl(request.url());
        setError(QNetworkReply::ConnectionRefusedError, QStringLiteral("Lectern makes no network connections"));
        setFinished(true);
        // The caller connects to the reply's signals after it gets the reply.
        QMetaObject::invokeMethod(this, [this] {
            emit errorOccurred(error());
            emit finished();
        }, Qt::QueuedConnection);
    }

    void abort() override {}

protected:
    qint64 readData(char *, qint64) override { return -1; }
};

class OfflineManager : public QNetworkAccessManager {
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request, QIODevice *data) override
    {
        // These three never leave the machine: Qt reads them itself.
        const QUrl url = request.url();
        const QString scheme = url.scheme().toLower();
        if (scheme == u"data" || scheme == u"qrc" || (url.isLocalFile() && url.host().isEmpty()))
            return QNetworkAccessManager::createRequest(operation, request, data);
        g_refused.fetch_add(1, std::memory_order_relaxed);
        return new RefusedReply(operation, request, this);
    }
};

} // namespace

// Called from the engine's loader threads too, so it keeps no state of its own.
QNetworkAccessManager *OfflineNetwork::create(QObject *parent)
{
    return new OfflineManager(parent);
}

int OfflineNetwork::refused()
{
    return g_refused.load(std::memory_order_relaxed);
}

} // namespace lectern
