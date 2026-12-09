// SPDX-License-Identifier: GPL-3.0-or-later
// What an attached file is, and where it may be written. An attachment comes from whoever made
// the PDF, so its name, declared type and bytes are checked here before anything reaches the disk.
#pragma once

#include <QByteArray>
#include <QDir>
#include <QString>

#include <expected>

namespace lectern::docpanels {

/// How the reader shows an attachment.
enum class ViewKind {
    Pdf,   ///< In a tab of its own.
    Text,  ///< In the preview dialog.
    Image, ///< In the preview dialog.
    Other, ///< Handed to another app, after the reader confirms.
};

struct FileType {
    ViewKind kind = ViewKind::Other;
    QString label;    ///< "PNG image", "CSV document".
    QString iconName; ///< A Phosphor icon.
    bool monospace = false; ///< Text that keeps its columns: tables, code, logs.
};

/// The type from the name and the declared MIME type. Neither is trusted for viewing: see sniff().
FileType declaredType(const QString &name, const QString &declaredMime);
/// The type the bytes support. A ".txt" holding binary, or a "PDF" without a PDF header, is
/// Other, so it is never shown as something it is not.
FileType sniff(const QString &name, const QString &declaredMime, const QByteArray &bytes);
/// Text in its own encoding: UTF-8, UTF-16 or UTF-32 by byte order mark, else Latin-1.
QString decodeText(QByteArrayView bytes);

/// A name that is one plain path component: the last part of any path in it, without control
/// characters, leading dots or characters that some file systems refuse. Never empty.
QString safeFileName(const QString &name);

/// Creates `path` and writes `bytes`. Fails when anything is already there, a dangling link included.
std::expected<void, QString> writeNewFile(const QString &path, const QByteArray &bytes);
/// Writes `bytes` to the first free name in `folder`: "notes.txt", "notes (2).txt"... `name`
/// must already be safe. Returns the path written.
std::expected<QString, QString> writeUniqueFile(const QDir &folder, const QString &name, const QByteArray &bytes);
/// Replaces `path` with `bytes` in one step. Only after the reader agreed to replace it.
std::expected<void, QString> replaceFile(const QString &path, const QByteArray &bytes);

/// "12 KB", or empty for an unknown size.
QString formatSize(qint64 bytes);

} // namespace lectern::docpanels
