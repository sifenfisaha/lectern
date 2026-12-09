// SPDX-License-Identifier: GPL-3.0-or-later
// Digital signatures: checking the ones in a PDF and adding a new one.
//
// Signing identities (a certificate with its private key) live in an NSS database that
// belongs to the reader, separate from any browser's.
#pragma once

#include "base/types.h"

#include <expected>

namespace lectern::sign {

enum class SignatureStatus {
    Valid,          ///< The signed bytes are intact.
    Modified,       ///< The document was changed after signing.
    Unverifiable,   ///< The signature could not be decoded or uses an unsupported method.
};

enum class CertificateStatus {
    Trusted,
    Untrusted, ///< Self-signed or from an issuer this machine does not trust.
    Expired,
    Revoked,
    Unknown,
};

struct SignatureInfo {
    QString fieldName;
    PageIndex page = -1;
    QRectF rect; ///< Where the signature is shown on that page, in points. Empty when invisible.
    SignatureStatus status = SignatureStatus::Unverifiable;
    CertificateStatus certificate = CertificateStatus::Unknown;
    QString signerName;
    QString signerSubject; ///< The certificate's subject distinguished name.
    QString issuer;
    QDateTime signedAt;
    QString reason;
    QString location;
    QString hashAlgorithm;
    bool coversWholeDocument = false; ///< False when content was appended after this signature.
};

/// Checks every signature in the PDF at `path`. An unsigned document gives an empty list.
std::expected<QVector<SignatureInfo>, QString> verify(const QString &path, const QByteArray &password = {});

/// A certificate with a private key that can sign.
struct Identity {
    QString nickname; ///< Its name in the identity store.
    QString commonName;
    QString email;
    QString issuer;
    QDateTime validFrom;
    QDateTime validUntil;
    bool selfSigned = false;
};

/// The reader's signing identities.
class IdentityStore {
public:
    /// Opens the store in `directory`, creating it when missing.
    static std::expected<IdentityStore, QString> open(const QString &directory);

    QString directory() const { return m_directory; }
    QVector<Identity> identities() const;
    /// Creates a self-signed identity valid for `years` years.
    std::expected<Identity, QString> createSelfSigned(const QString &commonName, const QString &email,
                                                      const QString &organization = {}, int years = 5);
    /// Imports an identity from a PKCS#12 file (.p12 or .pfx).
    std::expected<Identity, QString> importPkcs12(const QString &file, const QString &password);
    bool remove(const QString &nickname);

private:
    QString m_directory;
};

struct SignRequest {
    QString inputPath;
    QString outputPath; ///< May equal inputPath. The write is atomic.
    QByteArray documentPassword;
    QString identityNickname;
    PageIndex page = 0;
    QRectF rect;        ///< Where to show the signature, in points. Empty for an invisible one.
    QString reason;
    QString location;
};

/// Signs the PDF with an identity from `store`, as a standard PDF signature that other readers
/// can check. Earlier content, including earlier signatures, is preserved.
std::expected<void, QString> signDocument(const IdentityStore &store, const SignRequest &request);

} // namespace lectern::sign
