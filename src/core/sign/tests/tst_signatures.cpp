// SPDX-License-Identifier: GPL-3.0-or-later
#include "sign/signatures.h"

#include "pdf/document.h"
#include "test_support.h"

#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cctype>
#include <optional>

using namespace lectern;
using namespace lectern::sign;
using testing::copyFixture;
using testing::hasTool;
using testing::run;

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

bool near(const QRectF &a, const QRectF &b)
{
    return qAbs(a.left() - b.left()) < 1 && qAbs(a.top() - b.top()) < 1 && qAbs(a.right() - b.right()) < 1
        && qAbs(a.bottom() - b.bottom()) < 1;
}

QString describe(const QRectF &rect)
{
    return QStringLiteral("%1,%2 %3x%4").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height());
}

const SignatureInfo *findByField(const QVector<SignatureInfo> &signatures, const QString &fieldName)
{
    for (const SignatureInfo &signature : signatures) {
        if (signature.fieldName == fieldName)
            return &signature;
    }
    return nullptr;
}

struct SignedBytes {
    QByteArray content; ///< The byte ranges the signature covers, concatenated.
    QByteArray cms;     ///< The signature from /Contents, with the zero padding after it.
    qint64 hexStart = 0;
    qint64 hexLength = 0;
    qint64 rangeStart = 0; ///< Where the first range begins.
    qint64 rangeEnd = 0;   ///< Where the second range ends.
};

// Reads the last signature of a PDF from /ByteRange and /Contents, as any verifier must.
std::optional<SignedBytes> lastSignature(const QByteArray &pdf)
{
    static const QRegularExpression byteRange(QStringLiteral(R"(/ByteRange\s*\[\s*(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s*\])"));
    QRegularExpressionMatch last;
    for (auto matches = byteRange.globalMatch(QString::fromLatin1(pdf)); matches.hasNext();)
        last = matches.next();
    if (!last.hasMatch())
        return std::nullopt;
    const qint64 start1 = last.captured(1).toLongLong();
    const qint64 length1 = last.captured(2).toLongLong();
    const qint64 start2 = last.captured(3).toLongLong();
    const qint64 length2 = last.captured(4).toLongLong();
    const QByteArray contents = pdf.mid(start1 + length1, start2 - start1 - length1);
    if (!contents.startsWith('<') || !contents.endsWith('>') || start2 + length2 > pdf.size())
        return std::nullopt;

    SignedBytes signature;
    signature.content = pdf.mid(start1, length1) + pdf.mid(start2, length2);
    signature.hexStart = start1 + length1 + 1;
    signature.hexLength = contents.size() - 2;
    signature.cms = QByteArray::fromHex(contents.mid(1, signature.hexLength));
    signature.rangeStart = start1;
    signature.rangeEnd = start2 + length2;
    return signature;
}

testing::Run opensslVerify(const QDir &dir, const QByteArray &cms, const QByteArray &content)
{
    const QString cmsFile = dir.filePath(QStringLiteral("signature.der"));
    const QString contentFile = dir.filePath(QStringLiteral("content.bin"));
    if (!writeAll(cmsFile, cms) || !writeAll(contentFile, content))
        return {};
    return run(QStringLiteral("openssl"), {QStringLiteral("cms"), QStringLiteral("-verify"), QStringLiteral("-binary"),
                                           QStringLiteral("-inform"), QStringLiteral("DER"), QStringLiteral("-in"), cmsFile,
                                           QStringLiteral("-content"), contentFile, QStringLiteral("-noverify"),
                                           QStringLiteral("-out"), dir.filePath(QStringLiteral("verified.bin"))});
}

QStringList entries(const QDir &dir)
{
    return dir.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
}

} // namespace

class SignaturesTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();

    void unsignedDocumentsHaveNoSignatures();
    void verifyRejectsWhatItCannotRead();
    void signedDocumentVerifies();
    void opensslVerifiesTheSignature();
    void byteRangeLeavesOutOnlyTheSignature();
    void verifiesASignatureMadeByOpenSsl();
    void tamperingIsReportedAsModified();
    void contentAddedAfterSigningIsReported();
    void secondSignatureKeepsTheFirstValid();
    void signsInPlace();
    void unknownIdentityLeavesTheFileUntouched();
    void invalidRequestsLeaveTheFileUntouched();
    void invisibleSignatureVerifies();
    void storesInOneProcessStaySeparate();
    void signsWithAnImportedIdentity();
    void longReasonAndLocationAreCut();

private:
    SignRequest request(const QString &input, const QString &output) const;
    /// The signatures of `path`, which must have exactly one.
    std::optional<SignatureInfo> onlySignature(const QString &path) const;

    QTemporaryDir m_storeDir;
    std::optional<IdentityStore> m_store;
    Identity m_ada;
    const QRectF m_rect{60, 420, 220, 70};
};

SignRequest SignaturesTest::request(const QString &input, const QString &output) const
{
    SignRequest request;
    request.inputPath = input;
    request.outputPath = output;
    request.identityNickname = m_ada.nickname;
    request.page = 0;
    request.rect = m_rect;
    request.reason = QStringLiteral("I approve this document");
    request.location = QStringLiteral("Addis Ababa");
    return request;
}

std::optional<SignatureInfo> SignaturesTest::onlySignature(const QString &path) const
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

void SignaturesTest::initTestCase()
{
    auto store = IdentityStore::open(m_storeDir.path());
    QVERIFY2(store, qPrintable(store.error()));
    m_store = std::move(*store);
    const auto ada = m_store->createSelfSigned(QStringLiteral("Ada Lovelace"), QStringLiteral("ada@example.org"));
    QVERIFY2(ada, qPrintable(ada.error()));
    m_ada = *ada;
}

void SignaturesTest::unsignedDocumentsHaveNoSignatures()
{
    for (const char *name : {"twocol.pdf", "book.pdf"}) {
        const auto signatures = verify(testing::fixture(name));
        QVERIFY2(signatures, qPrintable(signatures.error()));
        QVERIFY(signatures->isEmpty());
    }
}

void SignaturesTest::verifyRejectsWhatItCannotRead()
{
    QTemporaryDir dir;
    QVERIFY(!verify(dir.filePath(QStringLiteral("missing.pdf"))));

    const QString text = dir.filePath(QStringLiteral("notes.pdf"));
    QVERIFY(writeAll(text, "These are notes, not a PDF.\n"));
    QVERIFY(!verify(text));

    QVERIFY(!verify(testing::fixture("encrypted.pdf")));
    const auto unlocked = verify(testing::fixture("encrypted.pdf"), "reader");
    QVERIFY2(unlocked, qPrintable(unlocked.error()));
    QVERIFY(unlocked->isEmpty());
}

void SignaturesTest::signedDocumentVerifies()
{
    QTemporaryDir dir;
    const QString input = copyFixture(QDir(dir.path()), "twocol.pdf");
    const QByteArray original = readAll(input);
    const QString output = dir.filePath(QStringLiteral("signed.pdf"));

    const auto signedOk = signDocument(*m_store, request(input, output));
    QVERIFY2(signedOk, qPrintable(signedOk.error()));
    QCOMPARE(readAll(input), original);

    if (hasTool("qpdf")) {
        const auto check = run(QStringLiteral("qpdf"), {QStringLiteral("--check"), output});
        QVERIFY2(check.exitCode == 0, qPrintable(check.output));
    }

    const auto signature = onlySignature(output);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QVERIFY(signature->coversWholeDocument);
    QCOMPARE(signature->signerName, QStringLiteral("Ada Lovelace"));
    QVERIFY2(signature->signerSubject.contains(QStringLiteral("CN=Ada Lovelace")), qPrintable(signature->signerSubject));
    QCOMPARE(signature->issuer, QStringLiteral("Ada Lovelace"));
    QCOMPARE(signature->certificate, CertificateStatus::Untrusted);
    QVERIFY(signature->signedAt.isValid());
    QVERIFY2(qAbs(signature->signedAt.secsTo(QDateTime::currentDateTimeUtc())) < 60,
             qPrintable(signature->signedAt.toString(Qt::ISODate)));
    QCOMPARE(signature->reason, QStringLiteral("I approve this document"));
    QCOMPARE(signature->location, QStringLiteral("Addis Ababa"));
    QVERIFY(!signature->hashAlgorithm.isEmpty());
    QVERIFY(!signature->fieldName.isEmpty());
    QCOMPARE(signature->page, 0);
    QVERIFY2(near(signature->rect, m_rect), qPrintable(describe(signature->rect)));
}

void SignaturesTest::opensslVerifiesTheSignature()
{
    if (!hasTool("openssl"))
        QSKIP("openssl is not installed");
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const auto signedOk = signDocument(*m_store, request(path, path));
    QVERIFY2(signedOk, qPrintable(signedOk.error()));

    const auto signature = lastSignature(readAll(path));
    QVERIFY(signature);
    const auto accepted = opensslVerify(QDir(dir.path()), signature->cms, signature->content);
    QVERIFY2(accepted.exitCode == 0, qPrintable(accepted.output));
    QCOMPARE(readAll(dir.filePath(QStringLiteral("verified.bin"))), signature->content);

    // The same check must fail when the signed bytes differ, or its success proves nothing.
    QByteArray changed = signature->content;
    changed[changed.size() / 2] = char(changed[changed.size() / 2] ^ 0x01);
    QVERIFY(opensslVerify(QDir(dir.path()), signature->cms, changed).exitCode != 0);
}

void SignaturesTest::byteRangeLeavesOutOnlyTheSignature()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const auto signedOk = signDocument(*m_store, request(path, path));
    QVERIFY2(signedOk, qPrintable(signedOk.error()));
    const QByteArray pdf = readAll(path);
    const auto signature = lastSignature(pdf);
    QVERIFY(signature);

    // ISO 32000-1, 12.8.1: the signed bytes are the whole file but the /Contents hex string.
    QCOMPARE(signature->rangeStart, 0);
    QCOMPARE(signature->rangeEnd, pdf.size());
    const QByteArray hex = pdf.mid(signature->hexStart, signature->hexLength);
    QVERIFY(std::ranges::all_of(hex, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }));
    static const QRegularExpression contentsKey(QStringLiteral(R"(/Contents\s*$)"));
    const QByteArray before = pdf.left(signature->hexStart - 1).right(16);
    QVERIFY2(contentsKey.match(QString::fromLatin1(before)).hasMatch(), before.constData());
}

void SignaturesTest::verifiesASignatureMadeByOpenSsl()
{
    if (!hasTool("openssl"))
        QSKIP("openssl is not installed");
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const auto signedOk = signDocument(*m_store, request(path, path));
    QVERIFY2(signedOk, qPrintable(signedOk.error()));
    QByteArray pdf = readAll(path);
    const auto placeholder = lastSignature(pdf);
    QVERIFY(placeholder);

    // Replace the signature with one OpenSSL makes over the same bytes, with its own EC key.
    const QString key = dir.filePath(QStringLiteral("ec.pem"));
    const QString cert = dir.filePath(QStringLiteral("ec.crt"));
    const QString content = dir.filePath(QStringLiteral("content.bin"));
    const QString cms = dir.filePath(QStringLiteral("other.der"));
    QVERIFY(writeAll(content, placeholder->content));
    const QList<QStringList> steps{
        {QStringLiteral("genpkey"), QStringLiteral("-algorithm"), QStringLiteral("EC"), QStringLiteral("-pkeyopt"),
         QStringLiteral("ec_paramgen_curve:P-256"), QStringLiteral("-out"), key},
        {QStringLiteral("req"), QStringLiteral("-new"), QStringLiteral("-x509"), QStringLiteral("-key"), key,
         QStringLiteral("-days"), QStringLiteral("30"), QStringLiteral("-subj"), QStringLiteral("/CN=OpenSSL Signer"),
         QStringLiteral("-out"), cert},
        {QStringLiteral("cms"), QStringLiteral("-sign"), QStringLiteral("-binary"), QStringLiteral("-in"), content,
         QStringLiteral("-signer"), cert, QStringLiteral("-inkey"), key, QStringLiteral("-md"), QStringLiteral("sha256"),
         QStringLiteral("-nosmimecap"), QStringLiteral("-outform"), QStringLiteral("DER"), QStringLiteral("-out"), cms},
    };
    for (const QStringList &step : steps) {
        const auto result = run(QStringLiteral("openssl"), step);
        QVERIFY2(result.exitCode == 0, qPrintable(result.output));
    }
    QByteArray hex = readAll(cms).toHex();
    QVERIFY(hex.size() <= placeholder->hexLength);
    hex.append(QByteArray(placeholder->hexLength - hex.size(), '0'));
    pdf.replace(placeholder->hexStart, placeholder->hexLength, hex);
    QVERIFY(writeAll(path, pdf));

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QCOMPARE(signature->signerName, QStringLiteral("OpenSSL Signer"));
    QCOMPARE(signature->certificate, CertificateStatus::Untrusted);
    QVERIFY(signature->coversWholeDocument);
    QVERIFY2(qAbs(signature->signedAt.secsTo(QDateTime::currentDateTimeUtc())) < 60,
             qPrintable(signature->signedAt.toString(Qt::ISODate)));
}

void SignaturesTest::tamperingIsReportedAsModified()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const auto signedOk = signDocument(*m_store, request(path, path));
    QVERIFY2(signedOk, qPrintable(signedOk.error()));

    // The second line of the file is the binary comment "%\xd3\xeb...": changing a byte there
    // keeps the PDF readable but alters bytes the signature covers.
    QByteArray pdf = readAll(path);
    const qsizetype comment = pdf.indexOf('\n') + 1;
    QCOMPARE(pdf.at(comment), '%');
    const auto signature = lastSignature(pdf);
    QVERIFY(signature && signature->hexStart > comment + 1);
    pdf[comment + 1] = char(pdf[comment + 1] ^ 0x01);
    QVERIFY(writeAll(path, pdf));

    const auto tampered = onlySignature(path);
    QVERIFY(tampered);
    QCOMPARE(tampered->status, SignatureStatus::Modified);
}

void SignaturesTest::contentAddedAfterSigningIsReported()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const auto signedOk = signDocument(*m_store, request(path, path));
    QVERIFY2(signedOk, qPrintable(signedOk.error()));
    {
        auto document = pdf::Document::open(path);
        QVERIFY2(document, qPrintable(document.error().message));
        Annotation highlight;
        highlight.id = QStringLiteral("added-after-signing");
        highlight.kind = AnnotationKind::Highlight;
        highlight.page = 0;
        highlight.color = QColor(255, 220, 0);
        highlight.rects = {QRectF(60, 100, 150, 12)};
        highlight.author = QStringLiteral("Reviewer");
        highlight.created = highlight.modified = QDateTime::currentDateTimeUtc();
        (*document)->addAnnotation(highlight);
        const auto saved = (*document)->save(path);
        QVERIFY2(saved, qPrintable(saved.error()));
    }

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QVERIFY(!signature->coversWholeDocument);
}

void SignaturesTest::secondSignatureKeepsTheFirstValid()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const auto first = signDocument(*m_store, request(path, path));
    QVERIFY2(first, qPrintable(first.error()));
    const auto firstSignature = onlySignature(path);
    QVERIFY(firstSignature);

    SignRequest again = request(path, path);
    again.rect = QRectF(60, 60, 220, 70);
    again.reason = QStringLiteral("Countersigned");
    const auto second = signDocument(*m_store, again);
    QVERIFY2(second, qPrintable(second.error()));

    const auto signatures = verify(path);
    QVERIFY2(signatures, qPrintable(signatures.error()));
    QCOMPARE(signatures->size(), 2);
    const SignatureInfo *earlier = findByField(*signatures, firstSignature->fieldName);
    QVERIFY(earlier);
    QCOMPARE(earlier->status, SignatureStatus::Valid);
    QVERIFY(!earlier->coversWholeDocument);
    QCOMPARE(earlier->reason, QStringLiteral("I approve this document"));

    const SignatureInfo &later = signatures->at(&signatures->first() == earlier ? 1 : 0);
    QVERIFY(later.fieldName != earlier->fieldName);
    QCOMPARE(later.status, SignatureStatus::Valid);
    QVERIFY(later.coversWholeDocument);
    QCOMPARE(later.reason, QStringLiteral("Countersigned"));
    QVERIFY2(near(later.rect, again.rect), qPrintable(describe(later.rect)));
}

// A signature's reason and location are written by whoever signed. The panel lays out every
// character of them, so megabytes there would hold the window as a long title does.
void SignaturesTest::longReasonAndLocationAreCut()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    SignRequest longer = request(path, path);
    longer.reason = QStringLiteral("Reason ") + QStringLiteral("word ").repeated(1000);
    longer.location = QStringLiteral("Place ") + QStringLiteral("word ").repeated(1000);
    const auto done = signDocument(*m_store, longer);
    QVERIFY2(done, qPrintable(done.error()));

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QVERIFY(signature->reason.startsWith(QStringLiteral("Reason word")));
    QVERIFY(signature->reason.endsWith(u'…'));
    QCOMPARE(signature->reason.size(), 2001);
    QVERIFY(signature->location.startsWith(QStringLiteral("Place word")));
    QCOMPARE(signature->location.size(), 301);
}

void SignaturesTest::signsInPlace()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "book.pdf");
    const qint64 unsignedSize = QFileInfo(path).size();
    SignRequest inPlace = request(path, path);
    inPlace.page = 1;

    const auto signedOk = signDocument(*m_store, inPlace);
    QVERIFY2(signedOk, qPrintable(signedOk.error()));
    QVERIFY(QFileInfo(path).size() > unsignedSize);
    QCOMPARE(entries(QDir(dir.path())), QStringList{QStringLiteral("book.pdf")});

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QCOMPARE(signature->page, 1);
    QVERIFY(signature->coversWholeDocument);
}

void SignaturesTest::unknownIdentityLeavesTheFileUntouched()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const QByteArray original = readAll(path);
    SignRequest unknown = request(path, path);
    unknown.identityNickname = QStringLiteral("Nobody");

    QVERIFY(!signDocument(*m_store, unknown));
    QCOMPARE(readAll(path), original);
    QCOMPARE(entries(QDir(dir.path())), QStringList{QStringLiteral("twocol.pdf")});
}

void SignaturesTest::invalidRequestsLeaveTheFileUntouched()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    const QByteArray original = readAll(path);

    SignRequest noPage = request(path, path);
    noPage.page = 99;
    QVERIFY(!signDocument(*m_store, noPage));

    SignRequest offPage = request(path, path);
    offPage.rect = QRectF(300, 500, 400, 200);
    QVERIFY(!signDocument(*m_store, offPage));

    QVERIFY(!signDocument(*m_store, request(path, QString())));
    QVERIFY(!signDocument(IdentityStore(), request(path, path)));

    const QString output = dir.filePath(QStringLiteral("out.pdf"));
    QVERIFY(!signDocument(*m_store, request(dir.filePath(QStringLiteral("missing.pdf")), output)));

    QCOMPARE(readAll(path), original);
    QCOMPARE(entries(QDir(dir.path())), QStringList{QStringLiteral("twocol.pdf")});
}

void SignaturesTest::invisibleSignatureVerifies()
{
    QTemporaryDir dir;
    const QString path = copyFixture(QDir(dir.path()), "twocol.pdf");
    SignRequest invisible = request(path, path);
    invisible.rect = QRectF();

    const auto signedOk = signDocument(*m_store, invisible);
    QVERIFY2(signedOk, qPrintable(signedOk.error()));
    if (hasTool("qpdf")) {
        const auto check = run(QStringLiteral("qpdf"), {QStringLiteral("--check"), path});
        QVERIFY2(check.exitCode == 0, qPrintable(check.output));
    }

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QVERIFY(signature->coversWholeDocument);
    QVERIFY2(signature->rect.isEmpty(), qPrintable(describe(signature->rect)));
    QCOMPARE(signature->signerName, QStringLiteral("Ada Lovelace"));
}

void SignaturesTest::storesInOneProcessStaySeparate()
{
    QTemporaryDir otherDir;
    auto other = IdentityStore::open(otherDir.path());
    QVERIFY2(other, qPrintable(other.error()));
    const auto grace = other->createSelfSigned(QStringLiteral("Grace Hopper"), QStringLiteral("grace@example.org"));
    QVERIFY2(grace, qPrintable(grace.error()));

    const auto ours = m_store->identities();
    const auto theirs = other->identities();
    QCOMPARE(theirs.size(), 1);
    QCOMPARE(theirs.first().commonName, QStringLiteral("Grace Hopper"));
    QVERIFY(std::ranges::none_of(ours, [](const Identity &i) { return i.commonName == QStringLiteral("Grace Hopper"); }));

    QTemporaryDir dir;
    const QString byGrace = copyFixture(QDir(dir.path()), "twocol.pdf");
    SignRequest graceSigns = request(byGrace, byGrace);
    graceSigns.identityNickname = grace->nickname;
    const auto signedByGrace = signDocument(*other, graceSigns);
    QVERIFY2(signedByGrace, qPrintable(signedByGrace.error()));
    const auto graceSignature = onlySignature(byGrace);
    QVERIFY(graceSignature);
    QCOMPARE(graceSignature->signerName, QStringLiteral("Grace Hopper"));
    QCOMPARE(graceSignature->status, SignatureStatus::Valid);

    // A store signs only with its own identities, and the first store still signs after the second opened.
    const QString byAda = copyFixture(QDir(dir.path()), "book.pdf");
    QVERIFY(!signDocument(*other, request(byAda, byAda)));
    const auto signedByAda = signDocument(*m_store, request(byAda, byAda));
    QVERIFY2(signedByAda, qPrintable(signedByAda.error()));
    const auto adaSignature = onlySignature(byAda);
    QVERIFY(adaSignature);
    QCOMPARE(adaSignature->signerName, QStringLiteral("Ada Lovelace"));
}

void SignaturesTest::signsWithAnImportedIdentity()
{
    if (!hasTool("openssl"))
        QSKIP("openssl is not installed");
    QTemporaryDir work;
    QString log;
    const QString p12 = testing::makePkcs12(QDir(work.path()), QStringLiteral("/CN=Imported Signer"), QStringLiteral("secret"), &log);
    QVERIFY2(!p12.isEmpty(), qPrintable(log));
    QTemporaryDir storeDir;
    auto store = IdentityStore::open(storeDir.path());
    QVERIFY2(store, qPrintable(store.error()));
    const auto imported = store->importPkcs12(p12, QStringLiteral("secret"));
    QVERIFY2(imported, qPrintable(imported.error()));

    const QString path = copyFixture(QDir(work.path()), "twocol.pdf");
    SignRequest byImported = request(path, path);
    byImported.identityNickname = imported->nickname;
    const auto signedOk = signDocument(*store, byImported);
    QVERIFY2(signedOk, qPrintable(signedOk.error()));

    const auto signature = onlySignature(path);
    QVERIFY(signature);
    QCOMPARE(signature->status, SignatureStatus::Valid);
    QCOMPARE(signature->signerName, QStringLiteral("Imported Signer"));
}

QTEST_GUILESS_MAIN(SignaturesTest)
#include "tst_signatures.moc"
