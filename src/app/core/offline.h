// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QQmlNetworkAccessManagerFactory>

namespace lectern {

/// Gives the interface engine a network manager that refuses every request.
///
/// Lectern makes no network connections. Left alone, the engine fetches any picture that rich
/// text names: a plugin's panel could send what it read out of the machine in an address.
class OfflineNetwork : public QQmlNetworkAccessManagerFactory {
public:
    QNetworkAccessManager *create(QObject *parent) override;

    /// Requests refused since the start.
    static int refused();
};

} // namespace lectern
