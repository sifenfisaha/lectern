// SPDX-License-Identifier: GPL-3.0-or-later
#include "docpanels_signatures.h"

#include "core/app.h"
#include "docpanels_files.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPainter>
#include <QPdfWriter>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QtConcurrent>

#include <algorithm>
#include <array>

namespace lectern {

using namespace docpanels;

namespace {

// Signature work runs here, one job at a time, so checks, new identities and signing never race
// over the certificate database.
QThreadPool *signThreads()
{
    static QThreadPool *const pool = [] {
        auto *threads = new QThreadPool(QCoreApplication::instance());
        threads->setMaxThreadCount(1);
        return threads;
    }();
    return pool;
}

QString storeDirectory()
{
    return App::instance()->dataDirectory() + QStringLiteral("/identities");
}

QString localAbsolute(const QString &pathOrUrl)
{
    const QString local = App::instance()->localPath(pathOrUrl);
    return local.isEmpty() ? QString() : QFileInfo(local).absoluteFilePath();
}

bool occupied(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

// What a reader can act on: whether the signed content is intact comes first, then whether the
// signer is who they say.
QString verdictOf(const sign::SignatureInfo &info)
{
    if (info.status == sign::SignatureStatus::Modified)
        return QStringLiteral("modified");
    if (info.status == sign::SignatureStatus::Unverifiable)
        return QStringLiteral("unknown");
    switch (info.certificate) {
    case sign::CertificateStatus::Trusted:
        return QStringLiteral("valid");
    case sign::CertificateStatus::Untrusted:
        return QStringLiteral("untrusted");
    case sign::CertificateStatus::Expired:
        return QStringLiteral("expired");
    case sign::CertificateStatus::Revoked:
        return QStringLiteral("revoked");
    case sign::CertificateStatus::Unknown:
        break;
    }
    return QStringLiteral("unknown");
}

// "CN=Test Signer,E=signer@example.com,O=Example" in any order becomes "Test Signer,
// signer@example.com, Example". Quotes and backslashes protect commas inside a value.
QString readableName(const QString &distinguishedName)
{
    QHash<QString, QString> parts;
    QString key;
    QString value;
    bool inValue = false;
    bool quoted = false;
    const auto flush = [&] {
        if (!key.trimmed().isEmpty())
            parts.insert(key.trimmed().toUpper(), value.trimmed());
        key.clear();
        value.clear();
        inValue = false;
    };
    for (qsizetype i = 0; i < distinguishedName.size(); ++i) {
        const QChar c = distinguishedName.at(i);
        if (c == u'\\' && i + 1 < distinguishedName.size()) {
            (inValue ? value : key).append(distinguishedName.at(++i));
        } else if (c == u'"') {
            quoted = !quoted;
        } else if (!quoted && (c == u',' || c == u';' || c == u'+')) {
            flush();
        } else if (!inValue && c == u'=') {
            inValue = true;
        } else {
            (inValue ? value : key).append(c);
        }
    }
    flush();
    QStringList shown;
    for (const char *attribute : {"CN", "E", "EMAIL", "EMAILADDRESS", "O", "OU", "L", "ST", "C"}) {
        const QString part = parts.value(QLatin1String(attribute));
        if (!part.isEmpty() && !shown.contains(part))
            shown.append(part);
    }
    return shown.isEmpty() ? distinguishedName : shown.join(QStringLiteral(", "));
}

QString formatDate(const QDateTime &time)
{
    return time.isValid() ? QLocale().toString(time.toLocalTime().date(), u"d MMM yyyy") : QString();
}

QString formatMoment(const QDateTime &time)
{
    if (!time.isValid())
        return {};
    const QDateTime local = time.toLocalTime();
    return QStringLiteral("%1, %2").arg(formatDate(local), QLocale().toString(local.time(), QLocale::ShortFormat));
}

// About three inches by one, half an inch in from the edges, and smaller on a small page.
QRectF stampRect(QSizeF page, const QString &corner)
{
    const double margin = std::min(36.0, page.width() * 0.06);
    const double width = std::min(216.0, page.width() - 2 * margin);
    const double height = std::min(64.0, page.height() / 4);
    const bool right = corner.endsWith(QLatin1String("right"));
    const bool bottom = corner.startsWith(QLatin1String("bottom"));
    return {right ? page.width() - margin - width : margin, bottom ? page.height() - margin - height : margin, width, height};
}

bool isCorner(const QString &corner)
{
    static const QStringList corners{QStringLiteral("top-left"), QStringLiteral("top-right"), QStringLiteral("bottom-left"),
                                     QStringLiteral("bottom-right")};
    return corners.contains(corner);
}

// The sign module keeps an identity's certificate inside its store and has no way to hand it
// out. A signature carries the signer's certificate, so the identity signs a blank page and the
// certificate is read back from that signature.
std::expected<QByteArray, QString> identityCertificate(const sign::IdentityStore &store, const QString &nickname)
{
    const QTemporaryDir work;
    if (!work.isValid())
        return std::unexpected(work.errorString());
    sign::SignRequest request;
    request.inputPath = work.filePath(QStringLiteral("blank.pdf"));
    request.outputPath = work.filePath(QStringLiteral("signed.pdf"));
    request.identityNickname = nickname;
    {
        QPdfWriter blank(request.inputPath);
        QPainter painter(&blank); // One empty page.
    }
    if (const auto signedBlank = sign::signDocument(store, request); !signedBlank)
        return std::unexpected(signedBlank.error());
    QFile file(request.outputPath);
    if (!file.open(QIODevice::ReadOnly))
        return std::unexpected(file.errorString());
    const auto certificates = signerCertificates(file.readAll());
    if (certificates.isEmpty())
        return std::unexpected(QObject::tr("The certificate could not be read"));
    return certificates.first().der;
}

} // namespace

// ---- SignatureList ----

SignatureList::SignatureList(QObject *parent) : QAbstractListModel(parent) {}

void SignatureList::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    beginResetModel();
    m_rows.clear();
    endResetModel();
    emit countChanged();
    if (session) {
        connect(session, &DocumentSession::statusChanged, this, &SignatureList::sessionStatusChanged);
        // The reader's marks are appended to the file after any signature, so a save changes
        // what each signature covers.
        connect(session, &DocumentSession::saved, this, &SignatureList::refresh);
    }
    sessionStatusChanged();
    emit sessionChanged();
}

void SignatureList::sessionStatusChanged()
{
    if (m_session && m_session->status() == DocumentSession::Status::Ready) {
        refresh();
        return;
    }
    ++m_generation;
    if (!m_rows.isEmpty()) {
        beginResetModel();
        m_rows.clear();
        endResetModel();
        emit countChanged();
    }
    setState(State::Waiting);
}

void SignatureList::setState(State state, const QString &error)
{
    if (m_state == state && m_error == error)
        return;
    m_state = state;
    m_error = error;
    emit stateChanged();
}

void SignatureList::refresh()
{
    if (!m_session || m_session->status() != DocumentSession::Status::Ready)
        return;
    const int generation = ++m_generation;
    setState(State::Checking);

    using Result = std::expected<QVector<Row>, QString>;
    QtConcurrent::run(signThreads(), [path = m_session->path(), password = m_session->ref().password, store = storeDirectory()]() -> Result {
        // The store first, and only when it exists: checking a document must not create one.
        // A certificate authority the reader trusts in the store then counts from the first check.
        QVector<sign::Identity> mine;
        if (QFileInfo(store).isDir()) {
            if (const auto opened = sign::IdentityStore::open(store))
                mine = opened->identities();
        }
        const auto verified = sign::verify(path, password);
        if (!verified)
            return std::unexpected(verified.error());
        QVector<Row> rows;
        if (verified->isEmpty())
            return rows;

        QVector<SignerCertificate> certificates;
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            if (const uchar *bytes = file.map(0, file.size()))
                certificates = signerCertificates(QByteArrayView(bytes, file.size()));
        }
        for (const sign::SignatureInfo &info : *verified) {
            Row row{info, std::nullopt, false};
            // Certificates come in file order, as the signatures do, so each goes to the first
            // signature still without one whose signer has its name.
            for (qsizetype i = 0; i < certificates.size(); ++i) {
                if (certificates[i].commonName == info.signerName) {
                    row.certificate = certificates.takeAt(i);
                    break;
                }
            }
            row.own = std::ranges::any_of(mine, [&](const sign::Identity &identity) {
                return identity.commonName == info.signerName && identity.issuer == info.issuer
                    && (!row.certificate || (row.certificate->validFrom == identity.validFrom && row.certificate->validUntil == identity.validUntil));
            });
            rows.append(row);
        }
        return rows;
    }).then(this, [this, generation](const Result &result) {
        if (generation != m_generation)
            return;
        if (!result) {
            setState(State::Failed, result.error());
            return;
        }
        beginResetModel();
        m_rows = *result;
        endResetModel();
        emit countChanged();
        setState(State::Ready);
    });
}

int SignatureList::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant SignatureList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    const sign::SignatureInfo &info = row.info;
    switch (role) {
    case SignerRole:
        return info.signerName.isEmpty() ? tr("Unknown signer") : info.signerName;
    case SignedAtRole:
        return formatMoment(info.signedAt);
    case VerdictRole:
        return verdictOf(info);
    case WholeRole:
        return info.coversWholeDocument;
    case PageRole:
        return info.page;
    case OffsetRole:
        return info.rect.isEmpty() ? 0.0 : info.rect.top();
    case SubjectRole:
        return readableName(info.signerSubject);
    case IssuerRole:
        return info.issuer;
    case SelfSignedRole:
        return !info.issuer.isEmpty() && info.issuer == info.signerName;
    case ValidityRole:
        return row.certificate && row.certificate->validFrom.isValid()
            ? tr("%1 to %2").arg(formatDate(row.certificate->validFrom), formatDate(row.certificate->validUntil))
            : QString();
    case ReasonRole:
        return info.reason;
    case LocationRole:
        return info.location;
    case OwnRole:
        return row.own;
    default:
        return {};
    }
}

QHash<int, QByteArray> SignatureList::roleNames() const
{
    return {{SignerRole, "signer"},     {SignedAtRole, "signedAt"}, {VerdictRole, "verdict"},       {WholeRole, "whole"},
            {PageRole, "page"},         {OffsetRole, "offset"},     {SubjectRole, "subject"},       {IssuerRole, "issuer"},
            {SelfSignedRole, "selfSigned"}, {ValidityRole, "validity"}, {ReasonRole, "reason"}, {LocationRole, "location"},
            {OwnRole, "own"}};
}

// ---- SigningController ----

SigningController::SigningController(QObject *parent) : QObject(parent) {}

bool SigningController::busy() const
{
    return m_phase == Phase::Loading || m_phase == Phase::Creating || m_phase == Phase::Signing || m_phase == Phase::Exporting;
}

void SigningController::setPhase(Phase phase, const QString &error)
{
    if (m_phase == phase && m_error == error)
        return;
    m_phase = phase;
    m_error = error;
    emit phaseChanged();
}

void SigningController::clearError()
{
    if (!busy())
        setPhase(Phase::Idle);
}

void SigningController::setIdentities(const QVector<sign::Identity> &identities)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    m_identities.clear();
    for (const sign::Identity &identity : identities) {
        m_identities.append(QVariantMap{
            {QStringLiteral("nickname"), identity.nickname},
            {QStringLiteral("commonName"), identity.commonName.isEmpty() ? identity.nickname : identity.commonName},
            {QStringLiteral("email"), identity.email},
            {QStringLiteral("issuer"), identity.issuer},
            {QStringLiteral("validUntil"), formatDate(identity.validUntil)},
            {QStringLiteral("selfSigned"), identity.selfSigned},
            {QStringLiteral("expired"), identity.validUntil.isValid() && identity.validUntil < now},
        });
    }
    m_identitiesLoaded = true;
    emit identitiesChanged();
}

void SigningController::loadIdentities()
{
    if (busy())
        return;
    setPhase(Phase::Loading);
    using Result = std::expected<QVector<sign::Identity>, QString>;
    QtConcurrent::run(signThreads(), [store = storeDirectory()]() -> Result {
        const auto opened = sign::IdentityStore::open(store);
        if (!opened)
            return std::unexpected(opened.error());
        return opened->identities();
    }).then(this, [this](const Result &result) {
        if (!result) {
            setPhase(Phase::LoadFailed, result.error());
            return;
        }
        setIdentities(*result);
        setPhase(Phase::Idle);
    });
}

void SigningController::createIdentity(const QString &name, const QString &email, const QString &organization)
{
    if (busy())
        return;
    setPhase(Phase::Creating);
    using Result = std::expected<std::pair<QString, QVector<sign::Identity>>, QString>;
    QtConcurrent::run(signThreads(), [store = storeDirectory(), name, email, organization]() -> Result {
        auto opened = sign::IdentityStore::open(store);
        if (!opened)
            return std::unexpected(opened.error());
        const auto created = opened->createSelfSigned(name, email, organization);
        if (!created)
            return std::unexpected(created.error());
        return std::make_pair(created->nickname, opened->identities());
    }).then(this, [this](const Result &result) {
        if (!result) {
            setPhase(Phase::CreateFailed, result.error());
            return;
        }
        setIdentities(result->second);
        setPhase(Phase::Idle);
        emit identityCreated(result->first);
    });
}

void SigningController::exportCertificate(const QString &nickname, const QString &pathOrUrl)
{
    if (busy())
        return;
    const QString path = localAbsolute(pathOrUrl);
    setPhase(Phase::Exporting);
    QtConcurrent::run(signThreads(), [store = storeDirectory(), nickname, path]() -> QString {
        const auto opened = sign::IdentityStore::open(store);
        if (!opened)
            return opened.error();
        const auto certificate = identityCertificate(*opened, nickname);
        if (!certificate)
            return certificate.error();
        // The file dialog already asked before replacing a file.
        const auto written = replaceFile(path, *certificate);
        return written ? QString() : written.error();
    }).then(this, [this, path](const QString &error) {
        if (!error.isEmpty()) {
            setPhase(Phase::ExportFailed, error);
            return;
        }
        setPhase(Phase::Idle);
        emit certificateExported(path);
    });
}

QUrl SigningController::certificateUrl(const QString &nickname) const
{
    const QDir documents(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    return QUrl::fromLocalFile(documents.absoluteFilePath(safeFileName(nickname) + QStringLiteral(".cer")));
}

QString SigningController::defaultOutputPath(DocumentSession *session) const
{
    if (!session)
        return {};
    const QFileInfo original(session->path());
    QDir folder = original.absoluteDir();
    if (!QFileInfo(folder.absolutePath()).isWritable())
        folder = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    const QString base = original.completeBaseName() + QStringLiteral("-signed");
    for (int n = 1;; ++n) {
        const QString name = n == 1 ? base + QStringLiteral(".pdf") : QStringLiteral("%1 (%2).pdf").arg(base, QString::number(n));
        if (!occupied(folder.absoluteFilePath(name)))
            return folder.absoluteFilePath(name);
    }
}

QString SigningController::outputProblem(DocumentSession *session, const QString &pathOrUrl) const
{
    const QString path = localAbsolute(pathOrUrl);
    if (path.isEmpty())
        return tr("Choose where to save the signed copy.");
    const QFileInfo output(path);
    const QFileInfo original(session ? session->path() : QString());
    if (output.absoluteFilePath() == original.absoluteFilePath()
        || (output.exists() && output.canonicalFilePath() == original.canonicalFilePath()))
        return tr("Choose a new file. The original stays as it is.");
    const QFileInfo folder(output.absolutePath());
    if (!folder.isDir())
        return tr("The folder %1 does not exist.").arg(folder.absoluteFilePath());
    if (!folder.isWritable())
        return tr("Lectern cannot write in %1.").arg(folder.absoluteFilePath());
    if (output.isDir())
        return tr("%1 is a folder.").arg(output.fileName());
    return {};
}

QVariantMap SigningController::stampGeometry(DocumentSession *session, int page, const QString &corner) const
{
    if (!session || page < 0 || page >= session->pageCount() || !isCorner(corner))
        return {};
    const QSizeF size = session->pageSizes().at(page);
    const QRectF rect = stampRect(size, corner);
    return {{QStringLiteral("x"), rect.x()},           {QStringLiteral("y"), rect.y()},
            {QStringLiteral("width"), rect.width()},   {QStringLiteral("height"), rect.height()},
            {QStringLiteral("pageWidth"), size.width()}, {QStringLiteral("pageHeight"), size.height()}};
}

void SigningController::sign(DocumentSession *session, const QVariantMap &options)
{
    if (busy() || !session || session->status() != DocumentSession::Status::Ready || session->pageCount() == 0)
        return;
    sign::SignRequest request;
    request.inputPath = session->path();
    request.outputPath = localAbsolute(options.value(QStringLiteral("outputPath")).toString());
    request.documentPassword = session->ref().password;
    request.identityNickname = options.value(QStringLiteral("identity")).toString();
    request.page = std::clamp(options.value(QStringLiteral("page")).toInt(), 0, session->pageCount() - 1);
    request.reason = options.value(QStringLiteral("reason")).toString().trimmed();
    request.location = options.value(QStringLiteral("location")).toString().trimmed();
    const QString corner = options.value(QStringLiteral("corner")).toString();
    if (isCorner(corner))
        request.rect = stampRect(session->pageSizes().at(request.page), corner);
    else if (!corner.isEmpty())
        return setPhase(Phase::SignFailed, tr("There is no corner called \"%1\".").arg(corner));

    if (request.identityNickname.isEmpty())
        return setPhase(Phase::SignFailed, tr("Choose an identity to sign with."));
    if (const QString problem = outputProblem(session, request.outputPath); !problem.isEmpty())
        return setPhase(Phase::SignFailed, problem);

    setPhase(Phase::Signing);
    if (!session->unsaved()) {
        startSigning(request);
        return;
    }
    // The copy is made from the file on disk, so the reader's latest marks are written first.
    const auto connections = std::make_shared<std::array<QMetaObject::Connection, 2>>();
    const auto disconnectAll = [connections] {
        for (const auto &connection : *connections)
            QObject::disconnect(connection);
    };
    (*connections)[0] = connect(session, &DocumentSession::saved, this, [this, request, disconnectAll] {
        disconnectAll();
        startSigning(request);
    });
    (*connections)[1] = connect(session, &DocumentSession::saveFailed, this, [this, disconnectAll](const QString &message) {
        disconnectAll();
        setPhase(Phase::SignFailed, tr("Your latest marks could not be saved first: %1").arg(message));
    });
    session->save();
}

void SigningController::startSigning(const sign::SignRequest &request)
{
    QtConcurrent::run(signThreads(), [request, store = storeDirectory()]() -> QString {
        const auto opened = sign::IdentityStore::open(store);
        if (!opened)
            return opened.error();
        const auto done = sign::signDocument(*opened, request);
        return done ? QString() : done.error();
    }).then(this, [this, output = request.outputPath](const QString &error) {
        if (!error.isEmpty()) {
            setPhase(Phase::SignFailed, error);
            return;
        }
        setPhase(Phase::Idle);
        emit signedTo(output);
    });
}

} // namespace lectern
