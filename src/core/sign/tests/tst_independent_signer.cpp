// SPDX-License-Identifier: GPL-3.0-or-later
// verify() against signatures no Lectern, Poppler or NSS code helped to make: each PDF is written
// byte by byte here and signed by openssl, and trust comes from an NSS database that certutil
// fills. Its own executable, because a store opened in a process stays open for the process.
#include "sign/signatures.h"

#include "test_support.h"

#include <QMap>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <expected>
#include <optional>

using namespace lectern::sign;
using namespace Qt::StringLiterals;
using testing::hasTool;

namespace {

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeAll(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

std::expected<void, QString> runTool(const QString &tool, const QStringList &arguments)
{
    const testing::Run result = testing::run(tool, arguments);
    if (result.exitCode != 0)
        return std::unexpected(u"%1 %2 failed:\n%3"_s.arg(tool, arguments.join(u' '), result.output));
    return {};
}

std::expected<void, QString> openssl(const QStringList &arguments)
{
    return runTool(u"openssl"_s, arguments);
}

/// A certificate and its private key, as PEM files.
struct Credentials {
    QString certificate;
    QString key;
};

const QStringList kThirtyDays{u"-days"_s, u"30"_s};

/// A certificate for `subject` that signs itself. OpenSSL makes it a certificate authority.
std::expected<Credentials, QString> selfSigned(const QDir &dir, const QString &name, const QString &subject,
                                               const QStringList &validity = kThirtyDays)
{
    const Credentials made{dir.filePath(name + u".pem"_s), dir.filePath(name + u".key"_s)};
    return openssl(QStringList{u"req"_s, u"-x509"_s, u"-newkey"_s, u"rsa:2048"_s, u"-noenc"_s, u"-keyout"_s, made.key,
                               u"-subj"_s, subject, u"-out"_s, made.certificate}
                   + validity)
        .transform([&] { return made; });
}

/// A certificate for `subject`, issued by `issuer`, that may sign documents and nothing else.
std::expected<Credentials, QString> issuedBy(const Credentials &issuer, const QDir &dir, const QString &name,
                                             const QString &subject, const QStringList &validity = kThirtyDays)
{
    const Credentials made{dir.filePath(name + u".pem"_s), dir.filePath(name + u".key"_s)};
    const QString request = dir.filePath(name + u".csr"_s);
    const QString extensions = dir.filePath(name + u".ext"_s);
    if (!writeAll(extensions, "basicConstraints=CA:FALSE\nkeyUsage=critical,digitalSignature,nonRepudiation\n"))
        return std::unexpected(u"Cannot write %1"_s.arg(extensions));
    return openssl({u"req"_s, u"-new"_s, u"-newkey"_s, u"rsa:2048"_s, u"-noenc"_s, u"-keyout"_s, made.key, u"-subj"_s,
                    subject, u"-out"_s, request})
        .and_then([&] {
            return openssl(QStringList{u"x509"_s, u"-req"_s, u"-in"_s, request, u"-CA"_s, issuer.certificate, u"-CAkey"_s,
                                       issuer.key, u"-extfile"_s, extensions, u"-out"_s, made.certificate}
                           + validity);
        })
        .transform([&] { return made; });
}

/// Makes an NSS database in `directory` with certutil, trusting `authority` to issue certificates
/// that sign documents (the S/MIME trust bit, which NSS checks for document signers).
std::expected<void, QString> databaseTrusting(const QString &directory, const QString &nickname, const QString &authority)
{
    if (!QDir().mkpath(directory))
        return std::unexpected(u"Cannot create %1"_s.arg(directory));
    const QString database = u"sql:"_s + directory;
    return runTool(u"certutil"_s, {u"-N"_s, u"-d"_s, database, u"--empty-password"_s}).and_then([&] {
        return runTool(u"certutil"_s, {u"-A"_s, u"-d"_s, database, u"-n"_s, nickname, u"-t"_s, u",C,"_s, u"-a"_s, u"-i"_s, authority});
    });
}

/// A PDF built from bytes. Each revision appends objects, a cross-reference section for them and
/// a trailer, which is how ISO 32000 updates a file incrementally.
struct PdfBytes {
    QByteArray data = "%PDF-1.7\n%\xe2\xe3\xcf\xd3\n";
    qint64 lastXref = -1;
    int size = 1; ///< One more than the highest object number.

    void appendRevision(const QMap<int, QByteArray> &objects)
    {
        QByteArray xref = "xref\n";
        if (lastXref < 0)
            xref += "0 1\n0000000000 65535 f \n";
        for (const auto &[number, body] : objects.asKeyValueRange()) {
            xref += QByteArray::number(number) + " 1\n" + QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
            data += QByteArray::number(number) + " 0 obj\n" + body + "\nendobj\n";
            size = std::max(size, number + 1);
        }
        const qint64 offset = data.size();
        data += xref + "trailer\n<< /Size " + QByteArray::number(size) + " /Root 1 0 R";
        if (lastXref >= 0)
            data += " /Prev " + QByteArray::number(lastXref);
        data += " >>\nstartxref\n" + QByteArray::number(offset) + "\n%%EOF\n";
        lastXref = offset;
    }
};

const QByteArray kPageText = "Signed by openssl, not by Lectern";
const QByteArray kReason = "Approved outside Lectern";
const QByteArray kRangePlaceholder = "0000000000 0000000000 0000000000";
constexpr qsizetype kHexLength = 16384;

QByteArray stream(const QByteArray &content)
{
    return "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream";
}

QByteArray page(const QByteArray &extra = {})
{
    return "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 4 0 R /Resources << /Font << /F1 5 0 R >> >>"
        + extra + " >>";
}

/// One letter-size page that shows kPageText.
PdfBytes unsignedDocument()
{
    PdfBytes pdf;
    pdf.appendRevision({
        {1, "<< /Type /Catalog /Pages 2 0 R >>"},
        {2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>"},
        {3, page()},
        {4, stream("BT /F1 18 Tf 72 720 Td (" + kPageText + ") Tj ET")},
        {5, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"},
    });
    return pdf;
}

/// unsignedDocument() with a revision that adds a signature field on its page, shown at 72,600 to
/// 272,660 in PDF space, signed by `signer` with `openssl cms` over the bytes its /ByteRange
/// names. `alsoInclude` is one more certificate to put in the signature, such as the issuer's.
std::expected<PdfBytes, QString> signedDocument(const QDir &dir, const Credentials &signer, const QString &alsoInclude = {})
{
    PdfBytes pdf = unsignedDocument();
    const qint64 revision = pdf.data.size();
    const QByteArray now = QDateTime::currentDateTimeUtc().toString(u"yyyyMMddHHmmss").toLatin1();
    pdf.appendRevision({
        {1, "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [6 0 R] /SigFlags 3 >> >>"},
        {3, page(" /Annots [6 0 R]")},
        {6, "<< /Type /Annot /Subtype /Widget /FT /Sig /T (Signature1) /V 7 0 R /P 3 0 R /Rect [72 600 272 660] /F 132 >>"},
        {7, "<< /Type /Sig /Filter /Adobe.PPKLite /SubFilter /adbe.pkcs7.detached /ByteRange [0 " + kRangePlaceholder
                + "] /Contents <" + QByteArray(kHexLength, '0') + "> /Reason (" + kReason + ") /M (D:" + now + "Z) >>"},
    });

    // The signed bytes are the whole file but the /Contents string, its angle brackets included.
    QByteArray &bytes = pdf.data;
    const qint64 open = bytes.indexOf("/Contents <", revision) + qstrlen("/Contents ");
    const qint64 after = open + 1 + kHexLength + 1;
    if (bytes.at(open) != '<' || bytes.at(after - 1) != '>')
        return std::unexpected(u"The /Contents placeholder is not where it was written"_s);
    const QByteArray ranges = QByteArray::number(open).leftJustified(10) + ' ' + QByteArray::number(after).leftJustified(10)
        + ' ' + QByteArray::number(bytes.size() - after).leftJustified(10);
    bytes.replace(bytes.indexOf(kRangePlaceholder, revision), ranges.size(), ranges);

    const QString content = dir.filePath(u"signed-bytes.bin"_s);
    const QString cms = dir.filePath(u"signature.der"_s);
    if (!writeAll(content, bytes.left(open) + bytes.mid(after)))
        return std::unexpected(u"Cannot write %1"_s.arg(content));
    QStringList sign{u"cms"_s, u"-sign"_s, u"-binary"_s, u"-in"_s, content, u"-signer"_s, signer.certificate, u"-inkey"_s,
                     signer.key, u"-md"_s, u"sha256"_s, u"-outform"_s, u"DER"_s, u"-out"_s, cms};
    if (!alsoInclude.isEmpty())
        sign << u"-certfile"_s << alsoInclude;
    if (const auto made = openssl(sign); !made)
        return std::unexpected(made.error());
    const QByteArray hex = readAll(cms).toHex();
    if (hex.isEmpty() || hex.size() > kHexLength)
        return std::unexpected(u"The signature takes %1 hex digits, the placeholder %2"_s.arg(hex.size()).arg(kHexLength));
    bytes.replace(open + 1, hex.size(), hex);
    return pdf;
}

/// The signatures of `path`, which must have exactly one.
std::optional<SignatureInfo> onlySignature(const QString &path)
{
    const auto signatures = verify(path);
    if (!signatures) {
        qWarning() << signatures.error();
        return std::nullopt;
    }
    if (signatures->size() != 1) {
        qWarning() << "expected one signature, found" << signatures->size();
        return std::nullopt;
    }
    return signatures->first();
}

/// qpdf, which shares no code with Poppler, must read the file as well-formed, or a verdict on it
/// says little.
std::expected<void, QString> wellFormed(const QString &path)
{
    if (!hasTool("qpdf"))
        return {};
    return runTool(u"qpdf"_s, {u"--check"_s, path});
}

} // namespace

class IndependentSignerTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    void verifiesADocumentSignedWithoutLectern();
    void checkingAgainGivesTheSameVerdict();
    void changedSignedBytesAreReported_data();
    void changedSignedBytesAreReported();
    void revisionAppendedAfterSigningIsReported();
    void signerIsTrustedOnlyOnceItsAuthorityIs();
    void expiredSignerIsReported();
    void messageWithoutASignerIsNotASignature();

private:
    QString write(const QByteArray &pdf, const QString &name) const;

    QTemporaryDir m_dir;
    PdfBytes m_signed; ///< Signed by a self-signed certificate.
};

QString IndependentSignerTest::write(const QByteArray &pdf, const QString &name) const
{
    const QString path = m_dir.filePath(name);
    return writeAll(path, pdf) ? path : QString();
}

void IndependentSignerTest::initTestCase()
{
    if (!hasTool("openssl"))
        QSKIP("openssl is not installed");
    const QDir dir(m_dir.path());
    const auto signer = selfSigned(dir, u"signer"_s, u"/CN=Independent Signer"_s);
    QVERIFY2(signer, qPrintable(signer.error()));
    const auto signedPdf = signedDocument(dir, *signer);
    QVERIFY2(signedPdf, qPrintable(signedPdf.error()));
    m_signed = *signedPdf;
}

void IndependentSignerTest::verifiesADocumentSignedWithoutLectern()
{
    const QString path = write(m_signed.data, u"signed.pdf"_s);
    QVERIFY(!path.isEmpty());
    const auto checked = wellFormed(path);
    QVERIFY2(checked, qPrintable(checked.error()));

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QVERIFY(signature->coversWholeDocument);
    QCOMPARE(signature->signerName, u"Independent Signer"_s);
    QVERIFY2(signature->signerSubject.contains(u"CN=Independent Signer"_s), qPrintable(signature->signerSubject));
    QCOMPARE(signature->issuer, u"Independent Signer"_s);
    QCOMPARE(signature->certificate, CertificateStatus::Untrusted);
    QCOMPARE(signature->fieldName, u"Signature1"_s);
    QCOMPARE(signature->page, 0);
    // 72,600 to 272,660 from the bottom of a 792-point page is 72,132 200x60 from its top.
    QCOMPARE(signature->rect.toRect(), QRect(72, 132, 200, 60));
    QCOMPARE(signature->reason, QString::fromLatin1(kReason));
    QCOMPARE(signature->hashAlgorithm, u"SHA-256"_s);
    QVERIFY2(qAbs(signature->signedAt.secsTo(QDateTime::currentDateTimeUtc())) < 60,
             qPrintable(signature->signedAt.toString(Qt::ISODate)));
}

void IndependentSignerTest::checkingAgainGivesTheSameVerdict()
{
    // The app checks a document each time it is shown, in one process.
    const QString path = write(m_signed.data, u"again.pdf"_s);
    QVERIFY(!path.isEmpty());
    for (int round = 1; round <= 3; ++round) {
        const auto signature = onlySignature(path);
        QVERIFY(signature);
        QCOMPARE(signature->status, SignatureStatus::Valid);
        QCOMPARE(signature->certificate, CertificateStatus::Untrusted);
    }
}

void IndependentSignerTest::changedSignedBytesAreReported_data()
{
    QTest::addColumn<QByteArray>("changed");
    QTest::newRow("page text, before the signature") << kPageText;
    QTest::newRow("reason, after the signature") << kReason;
}

void IndependentSignerTest::changedSignedBytesAreReported()
{
    QFETCH(QByteArray, changed);
    QByteArray pdf = m_signed.data;
    const qsizetype at = pdf.indexOf(changed);
    QVERIFY(at > 0);
    // One letter for another: the file still parses, but no longer holds the bytes that were signed.
    pdf[at] = char(pdf[at] ^ 0x01);
    const QString path = write(pdf, u"changed.pdf"_s);
    QVERIFY(!path.isEmpty());

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Modified);
}

void IndependentSignerTest::revisionAppendedAfterSigningIsReported()
{
    // A later revision that replaces what the page shows, as an incremental update may.
    PdfBytes pdf = m_signed;
    pdf.appendRevision({{4, stream("BT /F1 18 Tf 72 720 Td (Changed after signing) Tj ET")}});
    const QString path = write(pdf.data, u"appended.pdf"_s);
    QVERIFY(!path.isEmpty());
    const auto checked = wellFormed(path);
    QVERIFY2(checked, qPrintable(checked.error()));

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QVERIFY(!signature->coversWholeDocument);
}

void IndependentSignerTest::signerIsTrustedOnlyOnceItsAuthorityIs()
{
    if (!hasTool("certutil"))
        QSKIP("certutil is not installed");
    QTemporaryDir work;
    const QDir dir(work.path());
    const auto authority = selfSigned(dir, u"authority"_s, u"/CN=Lectern Trust Test Authority"_s);
    QVERIFY2(authority, qPrintable(authority.error()));
    const auto signer = issuedBy(*authority, dir, u"chained"_s, u"/CN=Chained Signer"_s);
    QVERIFY2(signer, qPrintable(signer.error()));
    const auto pdf = signedDocument(dir, *signer, authority->certificate);
    QVERIFY2(pdf, qPrintable(pdf.error()));
    const QString path = dir.filePath(u"chained.pdf"_s);
    QVERIFY(writeAll(path, pdf->data));

    const auto before = onlySignature(path);
    QVERIFY(before);
    QCOMPARE(before->status, SignatureStatus::Valid);
    QCOMPARE(before->signerName, u"Chained Signer"_s);
    QCOMPARE(before->issuer, u"Lectern Trust Test Authority"_s);
    QCOMPARE(before->certificate, CertificateStatus::Untrusted);

    const QString storeDir = dir.filePath(u"store"_s);
    const auto made = databaseTrusting(storeDir, u"Lectern Trust Test Authority"_s, authority->certificate);
    QVERIFY2(made, qPrintable(made.error()));
    const auto store = IdentityStore::open(storeDir);
    QVERIFY2(store, qPrintable(store.error()));

    const auto after = onlySignature(path);
    QVERIFY(after);
    QCOMPARE(after->status, SignatureStatus::Valid);
    QCOMPARE(after->certificate, CertificateStatus::Trusted);
}

void IndependentSignerTest::expiredSignerIsReported()
{
    if (!hasTool("certutil"))
        QSKIP("certutil is not installed");
    QTemporaryDir work;
    const QDir dir(work.path());
    // A trusted authority valid since 2019, so that the signer's dates are the only fault.
    const auto authority = selfSigned(dir, u"authority"_s, u"/CN=Lectern Expiry Test Authority"_s,
                                      {u"-not_before"_s, u"20190101000000Z"_s, u"-days"_s, u"3650"_s});
    QVERIFY2(authority, qPrintable(authority.error()));
    const auto signer = issuedBy(*authority, dir, u"expired"_s, u"/CN=Expired Signer"_s,
                                 {u"-not_before"_s, u"20200101000000Z"_s, u"-not_after"_s, u"20210101000000Z"_s});
    QVERIFY2(signer, qPrintable(signer.error()));
    const auto made = databaseTrusting(dir.filePath(u"store"_s), u"Lectern Expiry Test Authority"_s, authority->certificate);
    QVERIFY2(made, qPrintable(made.error()));
    const auto store = IdentityStore::open(dir.filePath(u"store"_s));
    QVERIFY2(store, qPrintable(store.error()));

    const auto pdf = signedDocument(dir, *signer, authority->certificate);
    QVERIFY2(pdf, qPrintable(pdf.error()));
    const QString path = dir.filePath(u"expired.pdf"_s);
    QVERIFY(writeAll(path, pdf->data));

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QCOMPARE(signature->signerName, u"Expired Signer"_s);
    QCOMPARE(signature->certificate, CertificateStatus::Expired);
}

// What sits in /Contents is whatever the file's author put there. A PKCS#7 message that carries
// certificates and no signer is well-formed and signs nothing.
void IndependentSignerTest::messageWithoutASignerIsNotASignature()
{
    const QDir dir(m_dir.path());
    const QString bundle = dir.filePath(u"certificates-only.der"_s);
    const auto made = openssl({u"crl2pkcs7"_s, u"-nocrl"_s, u"-certfile"_s, dir.filePath(u"signer.pem"_s), u"-outform"_s, u"DER"_s,
                               u"-out"_s, bundle});
    QVERIFY2(made, qPrintable(made.error()));
    const QByteArray hex = readAll(bundle).toHex();
    QVERIFY(!hex.isEmpty() && hex.size() < kHexLength);

    QByteArray pdf = m_signed.data;
    const qsizetype open = pdf.indexOf("/Contents <") + qstrlen("/Contents <");
    pdf.replace(open, kHexLength, hex + QByteArray(kHexLength - hex.size(), '0'));
    const QString path = write(pdf, u"no-signer.pdf"_s);
    QVERIFY(!path.isEmpty());

    const auto signatures = verify(path);
    QVERIFY2(signatures, qPrintable(signatures ? QString() : signatures.error()));
    for (const SignatureInfo &signature : *signatures) {
        QVERIFY(signature.status != SignatureStatus::Valid);
        QVERIFY(signature.certificate != CertificateStatus::Trusted);
    }
}

QTEST_GUILESS_MAIN(IndependentSignerTest)
#include "tst_independent_signer.moc"
