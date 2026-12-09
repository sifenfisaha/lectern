// SPDX-License-Identifier: GPL-3.0-or-later
// The signer certificates inside a signed PDF, read from the bytes of its signatures.
//
// The sign module says who signed and whether the signature holds, but not when the signer's
// certificate is valid, and it cannot hand out an identity's certificate. Both live in the
// signature's CMS (PKCS#7) data, which this reads as plain bytes without NSS or Poppler.
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QVector>

#include <optional>

namespace lectern::docpanels {

struct SignerCertificate {
    QByteArray der;       ///< The certificate, as a .cer file holds it.
    QString commonName;   ///< Of its subject.
    QDateTime validFrom;  ///< UTC.
    QDateTime validUntil; ///< UTC.
};

/// The certificate that made a CMS signature: the one its signer information names, else the
/// first one it carries.
std::optional<SignerCertificate> signerCertificate(QByteArrayView cms);

/// The signer certificate of each signature in a PDF file's bytes, in file order. A signature
/// whose data cannot be read is left out.
QVector<SignerCertificate> signerCertificates(QByteArrayView pdf);

} // namespace lectern::docpanels
