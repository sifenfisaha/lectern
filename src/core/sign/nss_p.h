// SPDX-License-Identifier: GPL-3.0-or-later
// The NSS side of the module, in Qt types, for the code that drives Poppler.
#pragma once

#include "sign/signatures.h"

#include <expected>

namespace lectern::sign::detail {

/// Prepares this process's NSS for Poppler. Call it before any Poppler signature function.
std::expected<void, QString> initNss();

/// An identity as Poppler must name it to sign with it.
struct Signer {
    QString nssNickname; ///< "<store token>:<nickname>", unique across the stores open in this process.
    Identity identity;
};

/// The identity called `nickname` in the store at `storeDirectory`.
std::expected<Signer, QString> findSigner(const QString &storeDirectory, const QString &nickname);

/// Whether the signer of `cms`, a PKCS#7 signature, holds a certificate this process trusts for
/// signing, checked now and offline. Call it only when no Poppler document that read `cms` is
/// open: see the definition.
CertificateStatus certificateStatus(const QByteArray &cms);

} // namespace lectern::sign::detail
