// SPDX-License-Identifier: GPL-3.0-or-later
#include "sign/nss_p.h"
#include "sign/signatures.h"

#include <cert.h>
#include <certdb.h>
#include <cms.h>
#include <cryptohi.h>
#include <keyhi.h>
#include <nss.h>
#include <p12.h>
#include <pk11pub.h>
#include <prerror.h>
#include <prlink.h>
#include <secasn1.h>
#include <secerr.h>
#include <secmod.h>
extern "C" { // utilpars.h, unlike the other NSS headers, does not declare C linkage itself.
#include <utilpars.h>
}

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSet>
#include <QTimeZone>

#include <algorithm>
#include <climits>
#include <cstring>
#include <memory>
#include <mutex>
#include <tuple>
#include <vector>

namespace lectern::sign {

namespace {

template <auto Release>
struct Releaser {
    template <typename T>
    void operator()(T *object) const { Release(object); }
};
template <typename T, auto Release>
using Owned = std::unique_ptr<T, Releaser<Release>>;

void freeString(char *string)
{
    PORT_Free(string);
}

using Slot = Owned<PK11SlotInfo, PK11_FreeSlot>;
using Cert = Owned<CERTCertificate, CERT_DestroyCertificate>;
using CertList = Owned<CERTCertList, CERT_DestroyCertList>;
using PrivateKey = Owned<SECKEYPrivateKey, SECKEY_DestroyPrivateKey>;
using PublicKey = Owned<SECKEYPublicKey, SECKEY_DestroyPublicKey>;
using PublicKeyInfo = Owned<CERTSubjectPublicKeyInfo, SECKEY_DestroySubjectPublicKeyInfo>;
using Request = Owned<CERTCertificateRequest, CERT_DestroyCertificateRequest>;
using Validity = Owned<CERTValidity, CERT_DestroyValidity>;
using Name = Owned<CERTName, CERT_DestroyName>;
using NssString = Owned<char, freeString>;
using Pkcs12Decoder = Owned<SEC_PKCS12DecoderContext, SEC_PKCS12DecoderFinish>;
using CmsMessage = Owned<NSSCMSMessage, NSS_CMSMessage_Destroy>;

QString failure(const QString &what)
{
    const PRErrorCode code = PORT_GetError();
    const char *text = PR_ErrorToString(code, PR_LANGUAGE_I_DEFAULT);
    return QStringLiteral("%1: %2").arg(what, text && *text ? QString::fromUtf8(text) : QStringLiteral("NSS error %1").arg(code));
}

QString takeString(char *string)
{
    const NssString owned(string);
    return QString::fromUtf8(string);
}

QDateTime fromPRTime(PRTime time)
{
    return QDateTime::fromMSecsSinceEpoch(time / PR_USEC_PER_MSEC, QTimeZone::UTC);
}

PRTime toPRTime(const QDateTime &time)
{
    return time.toMSecsSinceEpoch() * PR_USEC_PER_MSEC;
}

// Poppler would load the system's trust anchors into the browser database it opens. The reader
// opens none, so it loads them itself; without them no signer could ever be Trusted.
void loadRootCertificates()
{
    if (SECMODModule *loaded = SECMOD_FindModule("Root Certs")) {
        SECMOD_DestroyModule(loaded);
        return;
    }
    char *library = PR_GetLibraryName(nullptr, "nssckbi");
    QByteArray spec = QByteArrayLiteral("name=\"Root Certs\" library=\"") + library + '"';
    PR_FreeLibraryName(library);
    if (SECMODModule *module = SECMOD_LoadUserModule(spec.data(), nullptr, PR_FALSE))
        SECMOD_DestroyModule(module);
}

// A token label holds at most 32 bytes, so a store's token is named by a digest of its path.
QByteArray tokenName(const QString &directory)
{
    return "Lectern " + QCryptographicHash::hash(directory.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
}

// The NSS token of the store in `directory`, a canonical path. The first call in a process opens
// the database there as a token of its own; later calls find that token.
std::expected<Slot, QString> storeSlot(const QString &directory)
{
    if (directory.isEmpty())
        return std::unexpected(QStringLiteral("The identity store is not open"));
    if (const auto started = detail::initNss(); !started)
        return std::unexpected(started.error());

    // NSS would open one database twice as two tokens, so finding and opening must not race.
    static std::mutex mutex;
    const std::lock_guard lock(mutex);
    const QByteArray token = tokenName(directory);
    if (Slot open{PK11_FindSlotByName(token.constData())})
        return open;

    const NssString configDir(NSSUTIL_Quote(QByteArray("sql:" + QFile::encodeName(directory)).constData(), '\''));
    const QByteArray spec = "configdir=" + QByteArray(configDir.get()) + " tokenDescription='" + token + '\'';
    Slot slot{SECMOD_OpenUserDB(spec.constData())};
    if (!slot)
        return std::unexpected(failure(QStringLiteral("Cannot open the identity store in %1").arg(directory)));

    QString problem;
    // An empty password lets the reader sign without ever asking for one.
    if (PK11_NeedUserInit(slot.get()) && PK11_InitPin(slot.get(), nullptr, "") != SECSuccess)
        problem = failure(QStringLiteral("Cannot set up the identity store in %1").arg(directory));
    else if (PK11_NeedLogin(slot.get()))
        problem = QStringLiteral("The identity store in %1 has a password, which the reader does not support").arg(directory);
    if (!problem.isEmpty()) {
        SECMOD_CloseUserDB(slot.get());
        return std::unexpected(problem);
    }
    return slot;
}

// NSS names a certificate in a store "<token>:<nickname>".
QString nicknameOf(const CERTCertificate *cert)
{
    const QString full = QString::fromUtf8(cert->nickname);
    return full.mid(full.indexOf(u':') + 1);
}

std::vector<Cert> certsIn(PK11SlotInfo *slot)
{
    std::vector<Cert> certs;
    const CertList list{PK11_ListCertsInSlot(slot)};
    if (!list)
        return certs;
    for (CERTCertListNode *node = CERT_LIST_HEAD(list.get()); !CERT_LIST_END(node, list.get()); node = CERT_LIST_NEXT(node)) {
        if (node->cert->nickname)
            certs.emplace_back(CERT_DupCertificate(node->cert));
    }
    return certs;
}

// The store's identities: its certificates whose private key it holds too.
std::vector<Cert> identityCerts(PK11SlotInfo *slot)
{
    std::vector<Cert> certs = certsIn(slot);
    std::erase_if(certs, [slot](const Cert &cert) {
        return !PrivateKey{PK11_FindPrivateKeyFromCert(slot, cert.get(), nullptr)};
    });
    return certs;
}

Identity toIdentity(CERTCertificate *cert)
{
    Identity identity;
    identity.nickname = nicknameOf(cert);
    identity.commonName = takeString(CERT_GetCommonName(&cert->subject));
    identity.email = QString::fromUtf8(CERT_GetFirstEmailAddress(cert));
    identity.issuer = takeString(CERT_GetCommonName(&cert->issuer));
    if (identity.issuer.isEmpty())
        identity.issuer = takeString(CERT_NameToAscii(&cert->issuer));
    PRTime notBefore = 0;
    PRTime notAfter = 0;
    if (CERT_GetCertTimes(cert, &notBefore, &notAfter) == SECSuccess) {
        identity.validFrom = fromPRTime(notBefore);
        identity.validUntil = fromPRTime(notAfter);
    }
    identity.selfSigned = cert->isRoot;
    return identity;
}

// The first of "base", "base (2)", "base (3)"... that no certificate in `slot` is called. NSS reads
// a colon in a nickname as the end of a token name, so none is kept.
QString freeNickname(PK11SlotInfo *slot, QString base)
{
    base.replace(u':', u'-');
    if (base.isEmpty())
        base = QStringLiteral("Identity");
    QSet<QString> taken;
    for (const Cert &cert : certsIn(slot))
        taken.insert(nicknameOf(cert.get()));
    QString candidate = base;
    for (int n = 2; taken.contains(candidate); ++n)
        candidate = QStringLiteral("%1 (%2)").arg(base).arg(n);
    return candidate;
}

std::expected<Name, QString> makeSubject(const QString &commonName, const QString &email, const QString &organization)
{
    Name name{CERT_CreateName(nullptr)};
    const auto add = [&name](SECOidTag kind, int type, const QString &value) {
        if (value.isEmpty())
            return true;
        QByteArray utf8 = value.toUtf8();
        CERTAVA *ava = CERT_CreateAVA(name->arena, kind, type, utf8.data());
        CERTRDN *rdn = ava ? CERT_CreateRDN(name->arena, ava, nullptr) : nullptr;
        return rdn && CERT_AddRDN(name.get(), rdn) == SECSuccess;
    };
    if (!name || !add(SEC_OID_AVA_ORGANIZATION_NAME, SEC_ASN1_UTF8_STRING, organization)
        || !add(SEC_OID_AVA_COMMON_NAME, SEC_ASN1_UTF8_STRING, commonName)
        || !add(SEC_OID_PKCS9_EMAIL_ADDRESS, SEC_ASN1_IA5_STRING, email))
        return std::unexpected(failure(QStringLiteral("Cannot use \"%1\" in a certificate").arg(commonName)));
    return name;
}

// A positive serial number, random so that no two certificates share issuer and serial.
unsigned long randomSerial()
{
    unsigned long serial = 0;
    PK11_GenerateRandom(reinterpret_cast<unsigned char *>(&serial), sizeof serial);
    return (serial & LONG_MAX) | 1;
}

bool addKeyUsage(CERTCertificate *cert)
{
    void *extensions = CERT_StartCertExtensions(cert);
    if (!extensions)
        return false;
    unsigned char usage = KU_DIGITAL_SIGNATURE | KU_NON_REPUDIATION;
    SECItem bits{siBuffer, &usage, 1};
    const bool added = CERT_EncodeAndAddBitStrExtension(extensions, SEC_OID_X509_KEY_USAGE, &bits, PR_TRUE) == SECSuccess;
    return CERT_FinishExtensions(extensions) == SECSuccess && added;
}

bool selfSign(CERTCertificate *cert, SECKEYPrivateKey *key)
{
    const SECOidTag algorithm = SEC_GetSignatureAlgorithmOidTag(key->keyType, SEC_OID_SHA256);
    SECItem toBeSigned{};
    return SECOID_SetAlgorithmID(cert->arena, &cert->signature, algorithm, nullptr) == SECSuccess
        && SEC_ASN1EncodeItem(cert->arena, &toBeSigned, cert, SEC_ASN1_GET(CERT_CertificateTemplate))
        && SEC_DerSignData(cert->arena, &cert->derCert, toBeSigned.data, int(toBeSigned.len), key, algorithm) == SECSuccess;
}

SECItem *nicknameItem(const QByteArray &nickname)
{
    SECItem *item = SECITEM_AllocItem(nullptr, nullptr, unsigned(nickname.size()) + 1);
    if (item) {
        item->type = siAsciiString;
        std::memcpy(item->data, nickname.constData(), size_t(nickname.size()) + 1);
    }
    return item;
}

// Names each imported certificate: its PKCS#12 friendly name, or else its common name, made
// unique in the store.
SECStatus PR_CALLBACK chooseNickname(const CERTCertificate *cert, const SECItem *friendlyName, SECItem **nickname, void *slot)
{
    QString base;
    if (friendlyName && friendlyName->data) {
        const auto *text = reinterpret_cast<const char *>(friendlyName->data);
        base = QString::fromUtf8(text, qstrnlen(text, friendlyName->len));
    }
    if (base.isEmpty())
        base = takeString(CERT_GetCommonName(&cert->subject));
    *nickname = nicknameItem(freeNickname(static_cast<PK11SlotInfo *>(slot), base).toUtf8());
    return *nickname ? SECSuccess : SECFailure;
}

// chooseNickname already picked a name unused in the store, so NSS has nothing to resolve here.
// Should it report a collision anyway, the import stops rather than guess a name.
SECItem *PR_CALLBACK refuseNicknameCollision(SECItem *, PRBool *cancel, void *)
{
    *cancel = PR_TRUE;
    return nullptr;
}

} // namespace

std::expected<void, QString> detail::initNss()
{
    // Poppler starts NSS on its first signature call, with a browser's database from the home
    // directory, and NSS starts only once per process. Starting it first without any database
    // makes Poppler's start a no-op: the reader never opens a browser's keys, and every
    // IdentityStore adds its own database as a separate token.
    static const std::expected<void, QString> started = []() -> std::expected<void, QString> {
        if (!NSS_IsInitialized() && NSS_NoDB_Init(nullptr) != SECSuccess)
            return std::unexpected(failure(QStringLiteral("Cannot start NSS")));
        loadRootCertificates();
        return {};
    }();
    return started;
}

std::expected<detail::Signer, QString> detail::findSigner(const QString &storeDirectory, const QString &nickname)
{
    const auto slot = storeSlot(storeDirectory);
    if (!slot)
        return std::unexpected(slot.error());
    for (const Cert &cert : identityCerts(slot->get())) {
        if (nicknameOf(cert.get()) == nickname)
            return Signer{QString::fromUtf8(cert->nickname), toIdentity(cert.get())};
    }
    return std::unexpected(QStringLiteral("The identity store has no identity named \"%1\"").arg(nickname));
}

// Poppler 26.11 gives NSS a signature's certificates as copies that borrow memory Poppler later
// frees, and NSS keeps certificates it has checked for later checks. A certificate NSS first met
// through Poppler was then read from freed memory: one file came out Untrusted, then Unknown, and
// an authority trusted by a store opened later stayed untrusted. So Poppler checks only the signed
// bytes, and the certificate is checked here from copies NSS owns. NSS hands back a copy it
// already holds instead of making one, so no Poppler document that read `cms` may be open.
CertificateStatus detail::certificateStatus(const QByteArray &cms)
{
    QByteArray der = cms;
    SECItem item{siBuffer, reinterpret_cast<unsigned char *>(der.data()), unsigned(der.size())};
    const CmsMessage message{NSS_CMSMessage_CreateFromDER(&item, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)};
    // The bytes come from the file, so they may be any PKCS#7 message: only signed data, with a
    // signer in it, is read as such.
    if (!message || !NSS_CMSMessage_IsSigned(message.get()))
        return CertificateStatus::Unknown;
    NSSCMSContentInfo *content = NSS_CMSMessage_ContentLevel(message.get(), 0);
    const bool isSignedData = content && NSS_CMSContentInfo_GetContentTypeTag(content) == SEC_OID_PKCS7_SIGNED_DATA;
    auto *signedData = isSignedData ? static_cast<NSSCMSSignedData *>(NSS_CMSContentInfo_GetContent(content)) : nullptr;
    if (!signedData || NSS_CMSSignedData_SignerInfoCount(signedData) < 1)
        return CertificateStatus::Unknown;
    std::vector<Cert> certificates;
    for (SECItem **raw = signedData->rawCerts; raw && *raw; ++raw)
        certificates.emplace_back(CERT_NewTempCertificate(CERT_GetDefaultCertDB(), *raw, nullptr, PR_FALSE, PR_TRUE));
    NSSCMSSignerInfo *signerInfo = NSS_CMSSignedData_GetSignerInfo(signedData, 0);
    CERTCertificate *signer = signerInfo ? NSS_CMSSignerInfo_GetSigningCertificate(signerInfo, CERT_GetDefaultCertDB()) : nullptr;
    if (!signer)
        return CertificateStatus::Unknown;

    // Offline on purpose: opening a document must not contact a certificate authority, so
    // revocation is known only when NSS already holds it.
    CERTValInParam parameters[2];
    parameters[0].type = cert_pi_revocationFlags;
    parameters[0].value.pointer.revocation = CERT_GetClassicOCSPDisabledPolicy();
    parameters[1].type = cert_pi_end;
    if (CERT_PKIXVerifyCert(signer, certificateUsageEmailSigner, parameters, nullptr, nullptr) == SECSuccess)
        return CertificateStatus::Trusted;
    switch (PORT_GetError()) {
    case SEC_ERROR_UNKNOWN_ISSUER:
    case SEC_ERROR_UNTRUSTED_ISSUER:
        return CertificateStatus::Untrusted;
    case SEC_ERROR_EXPIRED_CERTIFICATE:
        return CertificateStatus::Expired;
    case SEC_ERROR_REVOKED_CERTIFICATE:
        return CertificateStatus::Revoked;
    default:
        return CertificateStatus::Unknown;
    }
}

std::expected<IdentityStore, QString> IdentityStore::open(const QString &directory)
{
    if (directory.isEmpty())
        return std::unexpected(QStringLiteral("No directory given for the identity store"));
    if (!QDir().mkpath(directory))
        return std::unexpected(QStringLiteral("Cannot create the directory %1").arg(directory));

    // One spelling per directory, so that one store is one token.
    const QString canonical = QFileInfo(directory).canonicalFilePath();
    if (const auto slot = storeSlot(canonical); !slot)
        return std::unexpected(slot.error());
    IdentityStore store;
    store.m_directory = canonical;
    return store;
}

QVector<Identity> IdentityStore::identities() const
{
    const auto slot = storeSlot(m_directory);
    if (!slot)
        return {};
    QVector<Identity> identities;
    for (const Cert &cert : identityCerts(slot->get()))
        identities.append(toIdentity(cert.get()));
    std::ranges::sort(identities, [](const Identity &a, const Identity &b) {
        return std::tie(a.nickname, a.validFrom) < std::tie(b.nickname, b.validFrom);
    });
    return identities;
}

std::expected<Identity, QString> IdentityStore::createSelfSigned(const QString &commonName, const QString &email,
                                                                 const QString &organization, int years)
{
    const QString name = commonName.trimmed();
    const QString mail = email.trimmed();
    if (name.isEmpty())
        return std::unexpected(QStringLiteral("A signing identity needs a name"));
    if (!mail.isEmpty() && (!mail.contains(u'@') || std::ranges::any_of(mail, [](QChar c) { return c.unicode() > 0x7f; })))
        return std::unexpected(QStringLiteral("\"%1\" is not an email address").arg(mail));
    if (years < 1)
        return std::unexpected(QStringLiteral("A signing identity must be valid for at least a year"));
    const auto slot = storeSlot(m_directory);
    if (!slot)
        return std::unexpected(slot.error());

    const auto subject = makeSubject(name, mail, organization.trimmed());
    if (!subject)
        return std::unexpected(subject.error());
    // NSS gives all certificates with one subject one nickname, so a second identity with this
    // subject could not be told apart from the first.
    for (const Cert &cert : certsIn(slot->get())) {
        if (CERT_CompareName(&cert->subject, subject->get()) == SECEqual)
            return std::unexpected(QStringLiteral("The store already has an identity for %1").arg(name));
    }

    PK11RSAGenParams keyParameters{.keySizeInBits = 3072, .pe = 65537};
    SECKEYPublicKey *generatedPublicKey = nullptr;
    const PrivateKey privateKey{PK11_GenerateKeyPair(slot->get(), CKM_RSA_PKCS_KEY_PAIR_GEN, &keyParameters,
                                                     &generatedPublicKey, PR_TRUE, PR_TRUE, nullptr)};
    const PublicKey publicKey{generatedPublicKey};
    if (!privateKey || !publicKey)
        return std::unexpected(failure(QStringLiteral("Cannot generate a key")));
    bool stored = false;
    const auto discardKeys = qScopeGuard([&] {
        if (!stored) {
            PK11_DestroyTokenObject(privateKey->pkcs11Slot, privateKey->pkcs11ID);
            PK11_DestroyTokenObject(publicKey->pkcs11Slot, publicKey->pkcs11ID);
        }
    });

    const QDateTime now = QDateTime::currentDateTimeUtc();
    const PublicKeyInfo publicKeyInfo{SECKEY_CreateSubjectPublicKeyInfo(publicKey.get())};
    const Request request{publicKeyInfo ? CERT_CreateCertificateRequest(subject->get(), publicKeyInfo.get(), nullptr) : nullptr};
    const Validity validity{CERT_CreateValidity(toPRTime(now), toPRTime(now.addYears(years)))};
    const Cert cert{request && validity ? CERT_CreateCertificate(randomSerial(), subject->get(), validity.get(), request.get()) : nullptr};
    if (!cert || !addKeyUsage(cert.get()) || !selfSign(cert.get(), privateKey.get()))
        return std::unexpected(failure(QStringLiteral("Cannot create a certificate for %1").arg(name)));

    QByteArray nickname = freeNickname(slot->get(), name).toUtf8();
    if (PK11_ImportDERCert(slot->get(), &cert->derCert, CK_INVALID_HANDLE, nickname.data(), PR_FALSE) != SECSuccess)
        return std::unexpected(failure(QStringLiteral("Cannot store the identity %1").arg(name)));
    const Cert storedCert{PK11_FindCertFromDERCertItem(slot->get(), &cert->derCert, nullptr)};
    if (!storedCert)
        return std::unexpected(failure(QStringLiteral("Cannot read back the identity %1").arg(name)));
    stored = true;
    PK11_SetPrivateKeyNickname(privateKey.get(), nickname.constData());
    return toIdentity(storedCert.get());
}

std::expected<Identity, QString> IdentityStore::importPkcs12(const QString &file, const QString &password)
{
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly))
        return std::unexpected(QStringLiteral("Cannot read %1: %2").arg(file, input.errorString()));
    QByteArray data = input.readAll();
    const auto slot = storeSlot(m_directory);
    if (!slot)
        return std::unexpected(slot.error());

    // A PKCS#12 password is a BMPString: UTF-16 big-endian, ending in a null character.
    QByteArray bmpPassword;
    for (const QChar c : password + QChar(u'\0')) {
        bmpPassword.append(char(c.unicode() >> 8));
        bmpPassword.append(char(c.unicode() & 0xff));
    }
    SECItem passwordItem{siBuffer, reinterpret_cast<unsigned char *>(bmpPassword.data()), unsigned(bmpPassword.size())};
    const Pkcs12Decoder decoder{SEC_PKCS12DecoderStart(&passwordItem, slot->get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)};
    if (!decoder
        || SEC_PKCS12DecoderUpdate(decoder.get(), reinterpret_cast<unsigned char *>(data.data()), data.size()) != SECSuccess
        || SEC_PKCS12DecoderVerify(decoder.get()) != SECSuccess) {
        if (PORT_GetError() == SEC_ERROR_BAD_PASSWORD)
            return std::unexpected(QStringLiteral("Wrong password for %1").arg(file));
        return std::unexpected(failure(QStringLiteral("Cannot read %1 as a PKCS#12 file").arg(file)));
    }
    if (SEC_PKCS12DecoderRenameCertNicknames(decoder.get(), chooseNickname, slot->get()) != SECSuccess
        || SEC_PKCS12DecoderValidateBags(decoder.get(), refuseNicknameCollision) != SECSuccess
        || SEC_PKCS12DecoderImportBags(decoder.get()) != SECSuccess)
        return std::unexpected(failure(QStringLiteral("Cannot import %1").arg(file)));

    const CertList imported{SEC_PKCS12DecoderGetCerts(decoder.get())};
    if (imported) {
        for (CERTCertListNode *node = CERT_LIST_HEAD(imported.get()); !CERT_LIST_END(node, imported.get()); node = CERT_LIST_NEXT(node)) {
            const Cert storedCert{PK11_FindCertFromDERCertItem(slot->get(), &node->cert->derCert, nullptr)};
            if (storedCert && PrivateKey{PK11_FindPrivateKeyFromCert(slot->get(), storedCert.get(), nullptr)})
                return toIdentity(storedCert.get());
        }
    }
    return std::unexpected(QStringLiteral("%1 holds no certificate with its private key").arg(file));
}

bool IdentityStore::remove(const QString &nickname)
{
    const auto slot = storeSlot(m_directory);
    if (!slot)
        return false;
    bool removed = false;
    for (const Cert &cert : identityCerts(slot->get())) {
        if (nicknameOf(cert.get()) == nickname && PK11_DeleteTokenCertAndKey(cert.get(), nullptr) == SECSuccess)
            removed = true;
    }
    return removed;
}

} // namespace lectern::sign
