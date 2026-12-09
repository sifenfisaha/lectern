// SPDX-License-Identifier: GPL-3.0-or-later
// Helpers shared by the sign tests: fixtures and the command-line tools that check the module
// from outside.
#pragma once

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

namespace testing {

inline QString fixture(const char *name)
{
    return QStringLiteral(LECTERN_FIXTURES_DIR "/") + QLatin1String(name);
}

/// Copies a fixture into `dir` and returns the copy's path.
inline QString copyFixture(const QDir &dir, const char *name)
{
    const QString copy = dir.filePath(QLatin1String(name));
    QFile::copy(fixture(name), copy);
    QFile::setPermissions(copy, QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    return copy;
}

struct Run {
    int exitCode = -1;
    QString output;
};

/// Runs a command-line tool to completion. exitCode is -1 when it could not run.
inline Run run(const QString &program, const QStringList &arguments, const QString &workingDirectory = {})
{
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setWorkingDirectory(workingDirectory);
    process.start(program, arguments);
    if (!process.waitForFinished(60000) || process.exitStatus() != QProcess::NormalExit)
        return {-1, QString::fromLocal8Bit(process.readAll())};
    return {process.exitCode(), QString::fromLocal8Bit(process.readAll())};
}

inline bool hasTool(const char *name)
{
    return !QStandardPaths::findExecutable(QLatin1String(name)).isEmpty();
}

/// Makes a PKCS#12 file with OpenSSL alone: an RSA key, a self-signed certificate for `subject`
/// (OpenSSL's "/CN=.../emailAddress=..." form), then `openssl pkcs12 -export`. Returns its path,
/// or an empty string with the tool's output in `log`.
inline QString makePkcs12(const QDir &dir, const QString &subject, const QString &password, QString *log)
{
    const QString key = dir.filePath(QStringLiteral("key.pem"));
    const QString cert = dir.filePath(QStringLiteral("cert.pem"));
    const QString p12 = dir.filePath(QStringLiteral("identity.p12"));
    const QList<QStringList> steps{
        {QStringLiteral("genpkey"), QStringLiteral("-algorithm"), QStringLiteral("RSA"), QStringLiteral("-pkeyopt"),
         QStringLiteral("rsa_keygen_bits:2048"), QStringLiteral("-out"), key},
        {QStringLiteral("req"), QStringLiteral("-new"), QStringLiteral("-x509"), QStringLiteral("-key"), key,
         QStringLiteral("-days"), QStringLiteral("365"), QStringLiteral("-subj"), subject, QStringLiteral("-out"), cert},
        {QStringLiteral("pkcs12"), QStringLiteral("-export"), QStringLiteral("-inkey"), key, QStringLiteral("-in"), cert,
         QStringLiteral("-passout"), QStringLiteral("pass:") + password, QStringLiteral("-out"), p12},
    };
    for (const QStringList &step : steps) {
        const Run result = run(QStringLiteral("openssl"), step);
        if (result.exitCode != 0) {
            *log = result.output;
            return {};
        }
    }
    return p12;
}

} // namespace testing
