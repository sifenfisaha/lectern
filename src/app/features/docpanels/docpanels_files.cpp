// SPDX-License-Identifier: GPL-3.0-or-later
#include "docpanels_files.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QLocale>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStringDecoder>

namespace lectern::docpanels {

namespace {

// The icon of a type: the first entry whose MIME type the type is or inherits.
struct IconRule {
    const char *mime;
    const char *icon;
};
constexpr IconRule iconRules[] = {
    {"application/pdf", "file-pdf"},
    {"text/csv", "file-csv"},
    {"text/html", "file-html"},
    {"text/x-csrc", "file-code"},
    {"application/x-shellscript", "file-code"},
    {"application/json", "file-code"},
    {"application/xml", "file-code"},
    {"text/plain", "file-text"},
    {"application/zip", "file-zip"},
    {"application/x-tar", "file-zip"},
    {"application/gzip", "file-zip"},
    {"application/x-7z-compressed", "file-zip"},
    {"application/vnd.rar", "file-zip"},
    {"application/msword", "file-doc"},
    {"application/vnd.openxmlformats-officedocument.wordprocessingml.document", "file-doc"},
    {"application/vnd.oasis.opendocument.text", "file-doc"},
    {"application/vnd.ms-excel", "file-xls"},
    {"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet", "file-xls"},
    {"application/vnd.oasis.opendocument.spreadsheet", "file-xls"},
    {"application/vnd.ms-powerpoint", "file-ppt"},
    {"application/vnd.openxmlformats-officedocument.presentationml.presentation", "file-ppt"},
    {"application/vnd.oasis.opendocument.presentation", "file-ppt"},
};

// Every kind of text but plain prose keeps its columns (tables, code, logs), so it is shown in a
// fixed-width font without wrapping.
bool keepsColumns(const QMimeType &type)
{
    return type.name() != QLatin1String("text/plain");
}

const QMimeDatabase &mimeDatabase()
{
    static const QMimeDatabase database;
    return database;
}

bool isViewableImage(const QMimeType &type)
{
    static const QList<QByteArray> supported = QImageReader::supportedMimeTypes();
    return supported.contains(type.name().toLatin1());
}

FileType describe(const QMimeType &type)
{
    FileType result;
    if (type.inherits(QStringLiteral("application/pdf")))
        result.kind = ViewKind::Pdf;
    else if (type.name().startsWith(QLatin1String("image/")) && isViewableImage(type))
        result.kind = ViewKind::Image;
    else if (type.inherits(QStringLiteral("text/plain")))
        result.kind = ViewKind::Text;
    result.monospace = result.kind == ViewKind::Text && keepsColumns(type);

    result.label = type.isDefault() ? QObject::tr("File") : type.comment();
    if (!result.label.isEmpty())
        result.label[0] = result.label[0].toUpper();

    const QString name = type.name();
    result.iconName = name.startsWith(QLatin1String("image/")) ? QStringLiteral("file-image")
        : name.startsWith(QLatin1String("audio/"))             ? QStringLiteral("file-audio")
        : name.startsWith(QLatin1String("video/"))             ? QStringLiteral("file-video")
                                                               : QStringLiteral("file");
    for (const IconRule &rule : iconRules) {
        if (type.inherits(QLatin1String(rule.mime))) {
            result.iconName = QLatin1String(rule.icon);
            break;
        }
    }
    return result;
}

QMimeType typeFromNameAndDeclared(const QString &name, const QString &declaredMime)
{
    const QMimeDatabase &database = mimeDatabase();
    const QMimeType declared = database.mimeTypeForName(declaredMime.trimmed());
    if (declared.isValid() && !declared.isDefault())
        return declared;
    return database.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
}

bool startsLikePdf(const QByteArray &bytes)
{
    // Readers accept a little junk before the header, so the PDF parser does too.
    return bytes.left(1024).contains("%PDF-");
}

bool looksLikeText(const QByteArray &bytes)
{
    const QByteArray head = bytes.left(8192);
    if (const auto encoding = QStringConverter::encodingForData(head); encoding && *encoding != QStringConverter::Utf8)
        return true; // A UTF-16 or UTF-32 byte order mark.
    return !head.contains('\0');
}

bool decodesAsImage(const QByteArray &bytes)
{
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    return reader.canRead();
}

bool occupied(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

} // namespace

FileType declaredType(const QString &name, const QString &declaredMime)
{
    return describe(typeFromNameAndDeclared(name, declaredMime));
}

FileType sniff(const QString &name, const QString &declaredMime, const QByteArray &bytes)
{
    FileType type = declaredType(name, declaredMime);
    const bool holds = type.kind == ViewKind::Pdf ? startsLikePdf(bytes)
        : type.kind == ViewKind::Image            ? decodesAsImage(bytes)
        : type.kind == ViewKind::Text             ? looksLikeText(bytes)
                                                  : true;
    if (!holds) {
        type = describe(mimeDatabase().mimeTypeForData(bytes));
        // Bytes that claim to be one thing and are another are not shown inside the app.
        type.kind = ViewKind::Other;
    }
    return type;
}

QString decodeText(QByteArrayView bytes)
{
    const auto encoding = QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8);
    QStringDecoder decoder(encoding);
    QString text = decoder(bytes);
    if (decoder.hasError())
        return QString::fromLatin1(bytes);
    return text;
}

QString safeFileName(const QString &name)
{
    // Only the last part of a path counts, whichever separator it uses: "../../x" becomes "x".
    const qsizetype cut = std::max(name.lastIndexOf(u'/'), name.lastIndexOf(u'\\'));
    QString safe;
    for (const QChar c : name.mid(cut + 1)) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
            continue;
        safe.append(QStringLiteral("<>:\"|?*").contains(c) ? QChar(u'_') : c);
    }
    // Leading dots would hide the file, trailing dots and spaces are dropped by some systems.
    while (!safe.isEmpty() && (safe.front() == u'.' || safe.front().isSpace()))
        safe.removeFirst();
    while (!safe.isEmpty() && (safe.back() == u'.' || safe.back().isSpace()))
        safe.removeLast();
    if (safe.isEmpty())
        safe = QStringLiteral("attachment");

    // Most file systems allow 255 bytes in a name. The extension is kept when shortening.
    const QFileInfo parts(safe);
    QString stem = parts.completeBaseName();
    const QString suffix = parts.suffix().isEmpty() ? QString() : u'.' + parts.suffix();
    while ((stem + suffix).toUtf8().size() > 200 && stem.size() > 1)
        stem.chop(1);
    return stem + suffix;
}

std::expected<void, QString> writeNewFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    // NewOnly is O_EXCL: the open fails on anything at the path, so nothing is ever overwritten.
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return std::unexpected(file.errorString());
    if (file.write(bytes) != bytes.size() || !file.flush()) {
        const QString error = file.errorString();
        file.remove();
        return std::unexpected(error);
    }
    return {};
}

std::expected<QString, QString> writeUniqueFile(const QDir &folder, const QString &name, const QByteArray &bytes)
{
    const QFileInfo parts(name);
    const QString suffix = parts.suffix().isEmpty() ? QString() : u'.' + parts.suffix();
    QString lastError;
    for (int n = 1; n < 1000; ++n) {
        const QString candidate = n == 1 ? name : QStringLiteral("%1 (%2)%3").arg(parts.completeBaseName(), QString::number(n), suffix);
        const QString path = folder.absoluteFilePath(candidate);
        if (occupied(path))
            continue;
        const auto written = writeNewFile(path, bytes);
        if (written)
            return path;
        lastError = written.error();
        if (!occupied(path))
            break; // Not a name clash: the folder refuses the write.
    }
    return std::unexpected(lastError.isEmpty() ? QObject::tr("Every name is taken") : lastError);
}

std::expected<void, QString> replaceFile(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return std::unexpected(file.errorString());
    if (file.write(bytes) != bytes.size() || !file.commit())
        return std::unexpected(file.errorString());
    return {};
}

QString formatSize(qint64 bytes)
{
    if (bytes < 0)
        return {};
    return QLocale().formattedDataSize(bytes, bytes < 1024 * 1024 ? 0 : 1, QLocale::DataSizeTraditionalFormat);
}

} // namespace lectern::docpanels
