// SPDX-License-Identifier: GPL-3.0-or-later
#include "sign/signatures.h"

#include "sign/nss_p.h"

#include <poppler-converter.h>
#include <poppler-form.h>
#include <poppler-qt6.h>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QTemporaryFile>
#include <QTimeZone>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>

namespace lectern::sign {

namespace {

using PopplerDoc = std::unique_ptr<Poppler::Document>;
using Validation = Poppler::SignatureValidationInfo;

std::expected<PopplerDoc, QString> load(const QString &path, const QByteArray &password)
{
    const QFileInfo file(path);
    if (!file.isFile() || !file.isReadable())
        return std::unexpected(QStringLiteral("Cannot read %1").arg(path));
    PopplerDoc doc = Poppler::Document::load(path, password, password);
    if (!doc)
        return std::unexpected(QStringLiteral("%1 is not a readable PDF").arg(path));
    if (doc->isLocked())
        return std::unexpected(QStringLiteral("%1 needs a password").arg(path));
    return doc;
}

SignatureStatus toStatus(Validation::SignatureStatus status)
{
    switch (status) {
    case Validation::SignatureValid:
        return SignatureStatus::Valid;
    // A signature value that does not match the signer's key proves no more than changed bytes do.
    case Validation::SignatureDigestMismatch:
    case Validation::SignatureInvalid:
        return SignatureStatus::Modified;
    default:
        return SignatureStatus::Unverifiable;
    }
}

CertificateStatus toCertificateStatus(Validation::CertificateStatus status)
{
    switch (status) {
    case Validation::CertificateTrusted:
        return CertificateStatus::Trusted;
    case Validation::CertificateUntrustedIssuer:
    case Validation::CertificateUnknownIssuer:
        return CertificateStatus::Untrusted;
    case Validation::CertificateExpired:
        return CertificateStatus::Expired;
    case Validation::CertificateRevoked:
        return CertificateStatus::Revoked;
    default:
        return CertificateStatus::Unknown;
    }
}

QString hashName(Validation::HashAlgorithm algorithm)
{
    switch (algorithm) {
    case Validation::HashAlgorithmMd2: return QStringLiteral("MD2");
    case Validation::HashAlgorithmMd5: return QStringLiteral("MD5");
    case Validation::HashAlgorithmSha1: return QStringLiteral("SHA-1");
    case Validation::HashAlgorithmSha224: return QStringLiteral("SHA-224");
    case Validation::HashAlgorithmSha256: return QStringLiteral("SHA-256");
    case Validation::HashAlgorithmSha384: return QStringLiteral("SHA-384");
    case Validation::HashAlgorithmSha512: return QStringLiteral("SHA-512");
    default: return {};
    }
}

struct Placement {
    PageIndex page = -1;
    QRectF rect;
};

// Document::signatures() finds every signature, also those on no page, but does not say where
// each is shown, so the signature widgets of the pages supply that.
QHash<QString, Placement> placements(const Poppler::Document &doc, qsizetype signatureCount)
{
    QHash<QString, Placement> found;
    for (int i = 0; i < doc.numPages() && found.size() < signatureCount; ++i) {
        const auto page = doc.page(i);
        if (!page)
            continue;
        const QSizeF size = page->pageSizeF();
        for (const auto &field : page->formFields()) {
            if (field->type() != Poppler::FormField::FormSignature)
                continue;
            const QRectF normalized = field->rect().normalized();
            const QRectF rect(normalized.x() * size.width(), normalized.y() * size.height(),
                              normalized.width() * size.width(), normalized.height() * size.height());
            found.insert(field->fullyQualifiedName(), {i, rect.isEmpty() ? QRectF() : rect});
        }
    }
    return found;
}

SignatureInfo check(const Poppler::FormFieldSignature &field, const Placement &placement)
{
    // Offline on purpose: opening a document must not contact a certificate authority, so
    // revocation is known only when NSS already holds it.
    const auto options = static_cast<Poppler::FormFieldSignature::ValidateOptions>(
        Poppler::FormFieldSignature::ValidateVerifyCertificate | Poppler::FormFieldSignature::ValidateWithoutOCSPRevocationCheck);
    const auto validation = field.validateAsync(options);
    const Validation &info = validation.first;
    const Poppler::CertificateInfo certificate = info.certificateInfo();

    SignatureInfo result;
    result.fieldName = field.fullyQualifiedName();
    result.page = placement.page;
    result.rect = placement.rect;
    result.status = toStatus(info.signatureStatus());
    result.certificate = toCertificateStatus(field.validateResult());
    result.signerName = info.signerName();
    result.signerSubject = info.signerSubjectDN();
    result.issuer = certificate.issuerInfo(Poppler::CertificateInfo::CommonName);
    if (result.issuer.isEmpty())
        result.issuer = certificate.issuerInfo(Poppler::CertificateInfo::DistinguishedName);
    if (info.signingTime() > 0)
        result.signedAt = QDateTime::fromSecsSinceEpoch(info.signingTime(), QTimeZone::UTC);
    result.reason = info.reason();
    result.location = info.location();
    result.hashAlgorithm = hashName(info.hashAlgorithm());
    result.coversWholeDocument = info.signsTotalDocument();
    return result;
}

// "Signature1", "Signature2"...: the first name no signature field of `doc` has.
QString freeFieldName(const Poppler::Document &doc)
{
    QSet<QString> taken;
    for (const auto &field : doc.signatures())
        taken.insert(field->fullyQualifiedName());
    int n = 1;
    while (taken.contains(QStringLiteral("Signature%1").arg(n)))
        ++n;
    return QStringLiteral("Signature%1").arg(n);
}

QStringList appearanceLines(const Identity &signer, const SignRequest &request)
{
    QStringList lines{QStringLiteral("Digitally signed by %1").arg(signer.commonName),
                      QStringLiteral("Date: %1").arg(QDateTime::currentDateTime().toString(u"yyyy-MM-dd HH:mm t"))};
    if (!request.reason.isEmpty())
        lines.append(QStringLiteral("Reason: %1").arg(request.reason));
    if (!request.location.isEmpty())
        lines.append(QStringLiteral("Location: %1").arg(request.location));
    return lines;
}

// Advance widths of Helvetica, the font Poppler draws a stamp in, for the characters from space
// to tilde, in thousandths of an em.
constexpr std::array<quint16, 95> kHelveticaWidths = {
    278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, // space to /
    556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556, // 0 to ?
    1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778, // @ to O
    667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, // P to _
    333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556, // ` to o
    556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584,      // p to ~
};

/// The width of `text` in ems. A character outside the table counts as a wide one.
double emWidth(QStringView text)
{
    double width = 0;
    for (const QChar c : text) {
        const int index = c.unicode() - 0x20;
        width += index >= 0 && index < int(kHelveticaWidths.size()) ? kHelveticaWidths[index] / 1000.0 : 0.8;
    }
    return width;
}

/// How many rows `line` takes when wrapped at whole words into `ems` of width.
int wrappedRows(const QString &line, double ems)
{
    int rows = 1;
    double used = 0;
    const double space = emWidth(u" ");
    for (const QString &word : line.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const double width = emWidth(word);
        if (used > 0 && used + space + width > ems) {
            ++rows;
            used = 0;
        }
        // A word wider than the box is cut over as many rows as it needs.
        if (width > ems) {
            rows += int(std::ceil(width / ems)) - 1;
            used = std::fmod(width, ems);
        } else {
            used += (used > 0 ? space : 0) + width;
        }
    }
    return rows;
}

// Poppler draws appearance text at a fixed size and clips what overflows, so the size is chosen
// here: the largest, up to `largest`, at which the lines fit `box` when wrapped at words. A row
// is taken as 1.2 em tall, a little more than Helvetica needs.
double fittingFontSize(const QStringList &lines, QSizeF box, double largest)
{
    constexpr double smallest = 4.0;
    for (double size = largest; size > smallest; size -= 0.5) {
        int rows = 0;
        for (const QString &line : lines)
            rows += wrappedRows(line, box.width() / size);
        if (rows * 1.2 * size <= box.height())
            return size;
    }
    return smallest;
}

QString signingError(const Poppler::PDFConverter &converter)
{
    QString reason;
    switch (converter.lastSigningResult()) {
    case Poppler::PDFConverter::KeyMissing:
        reason = QStringLiteral("the identity's private key is missing");
        break;
    case Poppler::PDFConverter::BadPassphrase:
        reason = QStringLiteral("the identity's key needs a password");
        break;
    case Poppler::PDFConverter::WriteFailed:
        reason = QStringLiteral("the signed file could not be written");
        break;
    case Poppler::PDFConverter::UnsupportedSignatureType:
        reason = QStringLiteral("the identity's key cannot make a standard PDF signature");
        break;
    default:
        reason = converter.lastSigningErrorDetails().data.toString();
    }
    return reason.isEmpty() ? QStringLiteral("Signing failed") : QStringLiteral("Signing failed: %1").arg(reason);
}

// Writes the signed document to `target`. The input is closed on return, so the caller may
// replace it with the result.
std::expected<void, QString> writeSigned(const SignRequest &request, const detail::Signer &signer, const QString &target)
{
    const auto doc = load(request.inputPath, request.documentPassword);
    if (!doc)
        return std::unexpected(doc.error());
    const auto page = (*doc)->page(request.page);
    if (!page)
        return std::unexpected(QStringLiteral("%1 has no page %2").arg(request.inputPath).arg(request.page + 1));
    const QSizeF size = page->pageSizeF();
    const QRectF rect = request.rect.normalized();
    if (!rect.isEmpty() && !QRectF(QPointF(0, 0), size).contains(rect))
        return std::unexpected(QStringLiteral("The signature does not fit on page %1").arg(request.page + 1));

    Poppler::PDFConverter::NewSignatureData data;
    data.setCertNickname(signer.nssNickname);
    data.setDocumentOwnerPassword(request.documentPassword);
    data.setDocumentUserPassword(request.documentPassword);
    data.setPage(request.page);
    data.setFieldPartialName(freeFieldName(**doc));
    data.setReason(request.reason);
    data.setLocation(request.location);
    // The detached PKCS#7 form of ISO 32000, which every reader that checks signatures accepts.
    data.setRequestedSignatureType(Poppler::SMimeSignatureType::adbe_pkcs7_detached);
    // Poppler refuses to sign without appearance text, even where an empty rectangle hides it.
    // It puts the name in the left half of the rectangle and the details in the right half.
    const QStringList details = appearanceLines(signer.identity, request);
    data.setSignatureLeftText(signer.identity.commonName);
    data.setSignatureText(details.join(u'\n'));
    data.setFontColor(Qt::black);
    data.setBorderColor(Qt::darkGray);
    data.setBorderWidth(1.0);
    if (!rect.isEmpty()) {
        data.setBoundingRectangle(QRectF(rect.x() / size.width(), rect.y() / size.height(),
                                         rect.width() / size.width(), rect.height() / size.height()));
        // Each half of the stamp, less the room its text should keep from the border.
        const QSizeF half(rect.width() / 2 - 10, rect.height() - 8);
        data.setLeftFontSize(fittingFontSize({signer.identity.commonName}, half, 20));
        data.setFontSize(fittingFontSize(details, half, 10));
    }

    const auto converter = (*doc)->pdfConverter();
    converter->setOutputFileName(target);
    if (!converter->sign(data))
        return std::unexpected(signingError(*converter));
    return {};
}

} // namespace

std::expected<QVector<SignatureInfo>, QString> verify(const QString &path, const QByteArray &password)
{
    const auto doc = load(path, password);
    if (!doc)
        return std::unexpected(doc.error());
    const auto fields = (*doc)->signatures();
    if (fields.empty())
        return QVector<SignatureInfo>{};
    if (const auto started = detail::initNss(); !started)
        return std::unexpected(started.error());

    const auto where = placements(**doc, qsizetype(fields.size()));
    QVector<SignatureInfo> signatures;
    for (const auto &field : fields) {
        if (field->signatureType() != Poppler::FormFieldSignature::UnsignedSignature)
            signatures.append(check(*field, where.value(field->fullyQualifiedName())));
    }
    return signatures;
}

std::expected<void, QString> signDocument(const IdentityStore &store, const SignRequest &request)
{
    if (request.outputPath.isEmpty())
        return std::unexpected(QStringLiteral("No output file given"));
    const auto signer = detail::findSigner(store.directory(), request.identityNickname);
    if (!signer)
        return std::unexpected(signer.error());

    // Poppler writes to a path, not a QSaveFile, so the atomic write is done by hand: into a
    // temporary file beside the output, renamed over it once complete.
    const QFileInfo output(request.outputPath);
    QTemporaryFile staging(output.absoluteDir().filePath(QStringLiteral(".%1.XXXXXX").arg(output.fileName())));
    if (!staging.open())
        return std::unexpected(QStringLiteral("Cannot write in %1: %2").arg(output.absolutePath(), staging.errorString()));
    staging.close();

    if (const auto written = writeSigned(request, *signer, staging.fileName()); !written)
        return written;
    QFile::setPermissions(staging.fileName(), QFileInfo(output.exists() ? request.outputPath : request.inputPath).permissions());
    std::error_code error;
    std::filesystem::rename(staging.filesystemFileName(), output.filesystemAbsoluteFilePath(), error);
    if (error)
        return std::unexpected(QStringLiteral("Cannot replace %1: %2").arg(request.outputPath, QString::fromStdString(error.message())));
    staging.setAutoRemove(false);
    return {};
}

} // namespace lectern::sign
