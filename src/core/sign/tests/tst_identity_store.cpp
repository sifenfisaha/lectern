// SPDX-License-Identifier: GPL-3.0-or-later
#include "sign/signatures.h"

#include "test_support.h"

#include <QTemporaryDir>
#include <QTest>

using namespace lectern::sign;
using testing::hasTool;
using testing::run;

namespace {

const Identity *findByNickname(const QVector<Identity> &identities, const QString &nickname)
{
    for (const Identity &identity : identities) {
        if (identity.nickname == nickname)
            return &identity;
    }
    return nullptr;
}

// Lists the nicknames in an NSS database with certutil, a reader independent of this process.
QString certutilListing(const QString &directory)
{
    return run(QStringLiteral("certutil"), {QStringLiteral("-L"), QStringLiteral("-d"), QStringLiteral("sql:") + directory}).output;
}

} // namespace

class IdentityStoreTest : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void openCreatesTheDirectory();
    void openRejectsWhatIsNotADirectory();
    void createdIdentityIsListed();
    void createRejectsBadInput();
    void unopenedStoreHasNothing();
    void removeDeletesTheIdentity();
    void storeSurvivesReopening();
    void importsPkcs12MadeByOpenSsl();
    void importRejectsWrongPasswordAndOtherFiles();
};

void IdentityStoreTest::openCreatesTheDirectory()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("profile/identities"));
    QVERIFY(!QFileInfo::exists(path));

    const auto store = IdentityStore::open(path);
    QVERIFY2(store, qPrintable(store.error()));
    QVERIFY(QFileInfo(path).isDir());
    QCOMPARE(QFileInfo(store->directory()), QFileInfo(path));
    QVERIFY(store->identities().isEmpty());
}

void IdentityStoreTest::openRejectsWhatIsNotADirectory()
{
    QTemporaryDir dir;
    const QString file = dir.filePath(QStringLiteral("plain.txt"));
    QFile out(file);
    QVERIFY(out.open(QIODevice::WriteOnly));
    out.write("not a directory");
    out.close();

    QVERIFY(!IdentityStore::open(file));
    QVERIFY(!IdentityStore::open(QString()));
}

void IdentityStoreTest::createdIdentityIsListed()
{
    QTemporaryDir dir;
    auto store = IdentityStore::open(dir.path());
    QVERIFY2(store, qPrintable(store.error()));

    const QDateTime now = QDateTime::currentDateTimeUtc();
    const auto created = store->createSelfSigned(QStringLiteral("Ada Lovelace"), QStringLiteral("ada@example.org"),
                                                 QStringLiteral("Analytical Engines"), 3);
    QVERIFY2(created, qPrintable(created.error()));
    QVERIFY(!created->nickname.isEmpty());

    const auto identities = store->identities();
    QCOMPARE(identities.size(), 1);
    const Identity &identity = identities.first();
    QCOMPARE(identity.nickname, created->nickname);
    QCOMPARE(identity.commonName, QStringLiteral("Ada Lovelace"));
    QCOMPARE(identity.email, QStringLiteral("ada@example.org"));
    QCOMPARE(identity.issuer, QStringLiteral("Ada Lovelace"));
    QVERIFY(identity.selfSigned);
    QVERIFY2(qAbs(identity.validFrom.secsTo(now)) < 60, qPrintable(identity.validFrom.toString(Qt::ISODate)));
    const qint64 days = identity.validFrom.daysTo(identity.validUntil);
    QVERIFY2(days >= 3 * 365 && days <= 3 * 366, qPrintable(QString::number(days)));
}

void IdentityStoreTest::createRejectsBadInput()
{
    QTemporaryDir dir;
    auto store = IdentityStore::open(dir.path());
    QVERIFY2(store, qPrintable(store.error()));

    QVERIFY(!store->createSelfSigned(QStringLiteral("  "), QStringLiteral("x@example.org")));
    QVERIFY(!store->createSelfSigned(QStringLiteral("Ada"), QStringLiteral("not an address")));
    QVERIFY(!store->createSelfSigned(QStringLiteral("Ada"), QStringLiteral("ada@example.org"), {}, 0));
    QVERIFY(store->identities().isEmpty());

    QVERIFY(store->createSelfSigned(QStringLiteral("Ada"), QStringLiteral("ada@example.org")));
    QVERIFY(!store->createSelfSigned(QStringLiteral("Ada"), QStringLiteral("ada@example.org")));
    QCOMPARE(store->identities().size(), 1);
}

void IdentityStoreTest::unopenedStoreHasNothing()
{
    IdentityStore store;
    QVERIFY(store.identities().isEmpty());
    QVERIFY(!store.createSelfSigned(QStringLiteral("Ada"), QStringLiteral("ada@example.org")));
    QVERIFY(!store.remove(QStringLiteral("Ada")));
}

void IdentityStoreTest::removeDeletesTheIdentity()
{
    QTemporaryDir dir;
    auto store = IdentityStore::open(dir.path());
    QVERIFY2(store, qPrintable(store.error()));
    const auto ada = store->createSelfSigned(QStringLiteral("Ada Lovelace"), QStringLiteral("ada@example.org"));
    const auto grace = store->createSelfSigned(QStringLiteral("Grace Hopper"), QStringLiteral("grace@example.org"));
    QVERIFY(ada && grace);
    QCOMPARE(store->identities().size(), 2);

    QVERIFY(store->remove(ada->nickname));
    const auto left = store->identities();
    QCOMPARE(left.size(), 1);
    QCOMPARE(left.first().nickname, grace->nickname);

    QVERIFY(!store->remove(ada->nickname));
    QVERIFY(!store->remove(QStringLiteral("Nobody")));
    QCOMPARE(store->identities().size(), 1);
}

void IdentityStoreTest::storeSurvivesReopening()
{
    QTemporaryDir dir;
    QString nickname;
    {
        auto store = IdentityStore::open(dir.path());
        QVERIFY2(store, qPrintable(store.error()));
        const auto created = store->createSelfSigned(QStringLiteral("Ada Lovelace"), QStringLiteral("ada@example.org"));
        QVERIFY2(created, qPrintable(created.error()));
        nickname = created->nickname;
    }

    const auto reopened = IdentityStore::open(dir.path());
    QVERIFY2(reopened, qPrintable(reopened.error()));
    const Identity *identity = findByNickname(reopened->identities(), nickname);
    QVERIFY(identity);
    QCOMPARE(identity->commonName, QStringLiteral("Ada Lovelace"));

    // This process keeps the database open, so the reopening above reads through NSS's open token.
    // A separate process proves the identity is on disk, in a database any NSS tool can read.
    if (!hasTool("certutil"))
        QSKIP("certutil is not installed");
    QVERIFY2(certutilListing(dir.path()).contains(nickname), qPrintable(certutilListing(dir.path())));
}

void IdentityStoreTest::importsPkcs12MadeByOpenSsl()
{
    if (!hasTool("openssl"))
        QSKIP("openssl is not installed");
    QTemporaryDir work;
    QString log;
    const QString p12 = testing::makePkcs12(QDir(work.path()), QStringLiteral("/CN=Grace Hopper/emailAddress=grace@example.org"),
                                            QStringLiteral("correct horse"), &log);
    QVERIFY2(!p12.isEmpty(), qPrintable(log));

    QTemporaryDir dir;
    auto store = IdentityStore::open(dir.path());
    QVERIFY2(store, qPrintable(store.error()));
    const auto imported = store->importPkcs12(p12, QStringLiteral("correct horse"));
    QVERIFY2(imported, qPrintable(imported.error()));

    const auto identities = store->identities();
    QCOMPARE(identities.size(), 1);
    const Identity &identity = identities.first();
    QCOMPARE(identity.nickname, imported->nickname);
    QCOMPARE(identity.commonName, QStringLiteral("Grace Hopper"));
    QCOMPARE(identity.email, QStringLiteral("grace@example.org"));
    QVERIFY(identity.selfSigned);
    const qint64 days = identity.validFrom.daysTo(identity.validUntil);
    QVERIFY2(days >= 364 && days <= 366, qPrintable(QString::number(days)));
}

void IdentityStoreTest::importRejectsWrongPasswordAndOtherFiles()
{
    if (!hasTool("openssl"))
        QSKIP("openssl is not installed");
    QTemporaryDir work;
    QString log;
    const QString p12 = testing::makePkcs12(QDir(work.path()), QStringLiteral("/CN=Grace Hopper"), QStringLiteral("right"), &log);
    QVERIFY2(!p12.isEmpty(), qPrintable(log));

    QTemporaryDir dir;
    auto store = IdentityStore::open(dir.path());
    QVERIFY2(store, qPrintable(store.error()));

    QVERIFY(!store->importPkcs12(p12, QStringLiteral("wrong")));
    QVERIFY(!store->importPkcs12(testing::fixture("twocol.pdf"), QStringLiteral("right")));
    QVERIFY(!store->importPkcs12(work.filePath(QStringLiteral("missing.p12")), QStringLiteral("right")));
    QVERIFY(store->identities().isEmpty());

    QVERIFY(store->importPkcs12(p12, QStringLiteral("right")));
    QCOMPARE(store->identities().size(), 1);
}

QTEST_GUILESS_MAIN(IdentityStoreTest)
#include "tst_identity_store.moc"
