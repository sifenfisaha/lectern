// SPDX-License-Identifier: GPL-3.0-or-later
// Digital signatures for the sidebar: the list of a document's signatures, checked off the
// interface thread, and the controller behind the signing dialog. All signature work goes
// through the sign module, which prepares the certificate database before Poppler touches it.
#pragma once

#include "core/document_session.h"
#include "docpanels_certificates.h"
#include "sign/signatures.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace lectern {

/// The signatures of a document, each with a verdict a reader can act on.
class SignatureList : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum class State {
        Waiting,  ///< No document, or one that is loading or locked.
        Checking, ///< The rows, if any, are from the previous check.
        Ready,
        Failed,
    };
    Q_ENUM(State)

    enum Roles {
        SignerRole = Qt::UserRole + 1,
        SignedAtRole,     ///< "9 Dec 2026, 18:04", or empty when the signature does not say.
        VerdictRole,      ///< "valid", "modified", "untrusted", "expired", "revoked" or "unknown".
        WholeRole,        ///< The signature covers the whole file as it is now.
        PageRole,         ///< Where its stamp is shown, or -1.
        OffsetRole,       ///< The top of the stamp on that page, in points.
        SubjectRole,      ///< "Test Signer, signer@example.com, Example Ltd".
        IssuerRole,
        SelfSignedRole,
        ValidityRole,     ///< "9 Dec 2026 to 9 Dec 2031", or empty when unknown.
        ReasonRole,
        LocationRole,
        OwnRole,          ///< Made with one of the reader's own identities.
    };

    explicit SignatureList(QObject *parent = nullptr);
    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    State state() const { return m_state; }
    QString error() const { return m_error; }
    int count() const { return int(m_rows.size()); }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// Checks the signatures again, as the file is on disk now.
    Q_INVOKABLE void refresh();

    struct Row {
        sign::SignatureInfo info;
        std::optional<docpanels::SignerCertificate> certificate;
        bool own = false;
    };

signals:
    void sessionChanged();
    void stateChanged();
    void countChanged();

private:
    void setState(State state, const QString &error = {});
    void sessionStatusChanged();

    QPointer<DocumentSession> m_session;
    State m_state = State::Waiting;
    QString m_error;
    QVector<Row> m_rows;
    int m_generation = 0;
};

/// Creates identities and signs documents for the signing dialog. One request runs at a time.
class SigningController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Phase phase READ phase NOTIFY phaseChanged)
    /// Why the last request failed, in the failure phases.
    Q_PROPERTY(QString error READ error NOTIFY phaseChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY phaseChanged)
    /// The reader's identities: nickname, commonName, email, issuer, validUntil, selfSigned, expired.
    Q_PROPERTY(QVariantList identities READ identities NOTIFY identitiesChanged)
    Q_PROPERTY(bool identitiesLoaded READ identitiesLoaded NOTIFY identitiesChanged)

public:
    enum class Phase { Idle, Loading, Creating, Signing, Exporting, LoadFailed, CreateFailed, SignFailed, ExportFailed };
    Q_ENUM(Phase)

    explicit SigningController(QObject *parent = nullptr);
    Phase phase() const { return m_phase; }
    QString error() const { return m_error; }
    bool busy() const;
    QVariantList identities() const { return m_identities; }
    bool identitiesLoaded() const { return m_identitiesLoaded; }

    Q_INVOKABLE void loadIdentities();
    Q_INVOKABLE void createIdentity(const QString &name, const QString &email, const QString &organization);
    /// Writes an identity's certificate, for the people who receive signed files to trust it.
    Q_INVOKABLE void exportCertificate(const QString &nickname, const QString &pathOrUrl);
    /// Where an exported certificate goes first: "<name>.cer" in Documents.
    Q_INVOKABLE QUrl certificateUrl(const QString &nickname) const;
    /// "<name>-signed.pdf" beside the document, or "<name>-signed (2).pdf" if that exists.
    Q_INVOKABLE QString defaultOutputPath(lectern::DocumentSession *session) const;
    /// Why the signed copy cannot go to `pathOrUrl`, or empty when it can.
    Q_INVOKABLE QString outputProblem(lectern::DocumentSession *session, const QString &pathOrUrl) const;
    /// Where a stamp in a corner ("top-left", "top-right", "bottom-left", "bottom-right") of a page
    /// sits, in points: x, y, width, height, and the page's pageWidth and pageHeight.
    Q_INVOKABLE QVariantMap stampGeometry(lectern::DocumentSession *session, int page, const QString &corner) const;
    /// Signs into a new file. `options`: identity (a nickname), outputPath, page, corner (empty
    /// for an invisible signature), reason, location. signedTo() follows.
    Q_INVOKABLE void sign(lectern::DocumentSession *session, const QVariantMap &options);
    Q_INVOKABLE void clearError();

signals:
    void phaseChanged();
    void identitiesChanged();
    void identityCreated(const QString &nickname);
    void signedTo(const QString &path);
    void certificateExported(const QString &path);

private:
    void setPhase(Phase phase, const QString &error = {});
    void setIdentities(const QVector<sign::Identity> &identities);
    void startSigning(const sign::SignRequest &request);

    Phase m_phase = Phase::Idle;
    QString m_error;
    QVariantList m_identities;
    bool m_identitiesLoaded = false;
};

} // namespace lectern
