// SPDX-License-Identifier: GPL-3.0-or-later
#include "docpanels_attachments.h"

#include "core/app.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QStandardPaths>
#include <QtConcurrent>

namespace lectern {

using namespace docpanels;

namespace {

// More text than this makes the preview slow to lay out, and nobody reads it in a dialog.
constexpr qsizetype PreviewLimit = 256 * 1024;

const QString FolderSetting = QStringLiteral("docpanels.saveFolder");

bool occupied(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

// What viewing a file came to, worked out off the interface thread.
struct Viewed {
    FileType type;
    QString path; ///< The copy written for a PDF tab or an image preview.
    QString text;
    bool truncated = false;
    QSize pixels; ///< An image's own size, so the preview never scales it up.
    QString error;
};

Viewed prepareView(const QString &name, const QString &mime, const QString &safeName, const QString &folder, const QByteArray &bytes)
{
    Viewed viewed;
    viewed.type = sniff(name, mime, bytes);
    switch (viewed.type.kind) {
    case ViewKind::Text:
        viewed.text = decodeText(QByteArrayView(bytes).first(std::min(bytes.size(), PreviewLimit)));
        viewed.truncated = bytes.size() > PreviewLimit;
        break;
    case ViewKind::Pdf:
    case ViewKind::Image: {
        if (!QDir().mkpath(folder)) {
            viewed.error = QObject::tr("Cannot write in %1").arg(folder);
            break;
        }
        viewed.path = QDir(folder).absoluteFilePath(safeName);
        if (viewed.type.kind == ViewKind::Image) {
            QBuffer buffer;
            buffer.setData(bytes);
            viewed.pixels = QImageReader(&buffer).size();
        }
        // A PDF copy already there is the same attachment, maybe with marks the reader made in
        // its tab since, so it is kept.
        if (viewed.type.kind == ViewKind::Pdf && occupied(viewed.path))
            break;
        if (const auto written = replaceFile(viewed.path, bytes); !written)
            viewed.error = written.error();
        break;
    }
    case ViewKind::Other:
        break;
    }
    return viewed;
}

} // namespace

void AttachmentList::setSession(DocumentSession *session)
{
    if (m_session == session)
        return;
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    if (session)
        connect(session, &DocumentSession::statusChanged, this, &AttachmentList::rebuild);
    rebuild();
    emit sessionChanged();
}

void AttachmentList::rebuild()
{
    beginResetModel();
    ++m_generation; // Reads and writes still running belong to the old list and are dropped.
    m_rows.clear();
    m_working.clear();
    if (m_session && m_session->status() == DocumentSession::Status::Ready) {
        for (const Attachment &attachment : m_session->attachments())
            m_rows.append({attachment, declaredType(attachment.name, attachment.mimeType), safeFileName(attachment.name)});
    }
    endResetModel();
    if (m_savingAll) {
        m_savingAll = false;
        emit savingAllChanged();
    }
    emit countChanged();
}

QString AttachmentList::summary() const
{
    qint64 total = 0;
    for (const Row &row : m_rows)
        total += std::max<qint64>(0, row.attachment.size);
    const QString files = m_rows.size() == 1 ? tr("1 file") : tr("%1 files").arg(m_rows.size());
    return total > 0 ? tr("%1, %2").arg(files, formatSize(total)) : files;
}

int AttachmentList::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant AttachmentList::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case NameRole:
        return row.attachment.name.isEmpty() ? row.safeName : row.attachment.name;
    case DescriptionRole:
        return row.attachment.description.trimmed();
    case TypeLabelRole:
        return row.type.label;
    case IconNameRole:
        return row.type.iconName;
    case SizeTextRole:
        return formatSize(row.attachment.size);
    case ViewableRole:
        return row.type.kind != ViewKind::Other;
    case WorkingRole:
        return m_working.contains(index.row());
    default:
        return {};
    }
}

QHash<int, QByteArray> AttachmentList::roleNames() const
{
    return {{NameRole, "name"},           {DescriptionRole, "description"}, {TypeLabelRole, "typeLabel"},
            {IconNameRole, "iconName"},   {SizeTextRole, "sizeText"},       {ViewableRole, "viewable"},
            {WorkingRole, "working"}};
}

void AttachmentList::setWorking(int row, bool working)
{
    if (row < 0 || row >= m_rows.size() || m_working.contains(row) == working)
        return;
    if (working)
        m_working.insert(row);
    else
        m_working.remove(row);
    const QModelIndex changed = index(row);
    emit dataChanged(changed, changed, {WorkingRole});
}

void AttachmentList::withBytes(int row, std::function<void(const QByteArray &)> done)
{
    if (!m_session || row < 0 || row >= m_rows.size())
        return;
    setWorking(row, true);
    const QPointer<AttachmentList> self(this);
    const int generation = m_generation;
    const qint64 expected = m_rows.at(row).attachment.size;
    m_session->readAttachment(m_rows.at(row).attachment.index, [self, generation, row, expected, done = std::move(done)](QByteArray bytes) {
        if (!self || self->m_generation != generation)
            return;
        if (bytes.isEmpty() && expected != 0) {
            self->setWorking(row, false);
            App::instance()->toast(tr("%1 could not be read from the document.").arg(self->m_rows.at(row).safeName), QStringLiteral("error"));
            return;
        }
        done(bytes);
    });
}

QString AttachmentList::cacheFolder(int row) const
{
    const QString document = m_session->fingerprint().isEmpty() ? QStringLiteral("unknown") : m_session->fingerprint().left(16);
    return QStringLiteral("%1/attachments/%2/%3")
        .arg(QStandardPaths::writableLocation(QStandardPaths::CacheLocation), document, QString::number(m_rows.at(row).attachment.index));
}

void AttachmentList::view(int row)
{
    if (row < 0 || row >= m_rows.size() || m_working.contains(row))
        return;
    const Row entry = m_rows.at(row);
    const QString folder = cacheFolder(row);
    withBytes(row, [this, row, entry, folder](const QByteArray &bytes) {
        const int generation = m_generation;
        QtConcurrent::run([entry, folder, bytes] {
            return prepareView(entry.attachment.name, entry.attachment.mimeType, entry.safeName, folder, bytes);
        }).then(this, [this, row, entry, generation](const Viewed &viewed) {
            if (generation != m_generation)
                return;
            setWorking(row, false);
            if (!viewed.error.isEmpty()) {
                App::instance()->toast(tr("%1 could not be opened: %2").arg(entry.safeName, viewed.error), QStringLiteral("error"));
                return;
            }
            switch (viewed.type.kind) {
            case ViewKind::Pdf:
                App::instance()->openFile(viewed.path);
                break;
            case ViewKind::Text:
            case ViewKind::Image: {
                QVariantMap preview = info(row);
                preview.insert(QStringLiteral("row"), row);
                preview.insert(QStringLiteral("kind"), viewed.type.kind == ViewKind::Text ? QStringLiteral("text") : QStringLiteral("image"));
                preview.insert(QStringLiteral("text"), viewed.text);
                preview.insert(QStringLiteral("monospace"), viewed.type.monospace);
                preview.insert(QStringLiteral("truncated"), viewed.truncated);
                preview.insert(QStringLiteral("source"), viewed.path.isEmpty() ? QUrl() : QUrl::fromLocalFile(viewed.path));
                preview.insert(QStringLiteral("pixelWidth"), std::max(0, viewed.pixels.width()));
                preview.insert(QStringLiteral("pixelHeight"), std::max(0, viewed.pixels.height()));
                emit previewReady(preview);
                break;
            }
            case ViewKind::Other:
                emit confirmOpen(row, entry.type.kind != ViewKind::Other);
                break;
            }
        });
    });
}

void AttachmentList::openExternally(int row)
{
    if (row < 0 || row >= m_rows.size() || m_working.contains(row))
        return;
    const QString path = QDir(cacheFolder(row)).absoluteFilePath(m_rows.at(row).safeName);
    withBytes(row, [this, row, path](const QByteArray &bytes) {
        const int generation = m_generation;
        QtConcurrent::run([path, bytes]() -> QString {
            if (!QDir().mkpath(QFileInfo(path).absolutePath()))
                return tr("Cannot write in %1").arg(QFileInfo(path).absolutePath());
            if (const auto written = replaceFile(path, bytes); !written)
                return written.error();
            // Readable and writable by the reader only, and never executable, whatever it holds.
            QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
            return {};
        }).then(this, [this, row, path, generation](const QString &error) {
            if (generation != m_generation)
                return;
            setWorking(row, false);
            if (error.isEmpty())
                App::instance()->openExternally(path);
            else
                App::instance()->toast(tr("%1 could not be opened: %2").arg(QFileInfo(path).fileName(), error), QStringLiteral("error"));
        });
    });
}

void AttachmentList::saveAs(int row, const QString &pathOrUrl, bool replace)
{
    if (row < 0 || row >= m_rows.size() || m_working.contains(row))
        return;
    const QString path = QFileInfo(App::instance()->localPath(pathOrUrl)).absoluteFilePath();
    if (!replace && occupied(path)) {
        emit conflict(row, path);
        return;
    }
    withBytes(row, [this, row, path, replace](const QByteArray &bytes) {
        const int generation = m_generation;
        QtConcurrent::run([path, bytes, replace]() -> QString {
            const auto written = replace ? replaceFile(path, bytes) : writeNewFile(path, bytes);
            return written ? QString() : written.error();
        }).then(this, [this, row, path, generation](const QString &error) {
            if (generation != m_generation)
                return;
            setWorking(row, false);
            if (error.isEmpty()) {
                rememberFolder(QFileInfo(path).absolutePath());
                App::instance()->toast(tr("Saved %1").arg(QFileInfo(path).fileName()), QStringLiteral("success"));
            } else {
                App::instance()->toast(tr("%1 was not saved: %2").arg(QFileInfo(path).fileName(), error), QStringLiteral("error"));
            }
        });
    });
}

void AttachmentList::saveBeside(int row, const QString &pathOrUrl)
{
    if (row < 0 || row >= m_rows.size() || m_working.contains(row))
        return;
    const QFileInfo target(App::instance()->localPath(pathOrUrl));
    const QString folder = target.absolutePath();
    const QString name = target.fileName();
    withBytes(row, [this, row, folder, name](const QByteArray &bytes) {
        const int generation = m_generation;
        QtConcurrent::run([folder, name, bytes] { return writeUniqueFile(QDir(folder), name, bytes); })
            .then(this, [this, row, folder, name, generation](const std::expected<QString, QString> &written) {
                if (generation != m_generation)
                    return;
                setWorking(row, false);
                if (written) {
                    rememberFolder(folder);
                    App::instance()->toast(tr("Saved as %1").arg(QFileInfo(*written).fileName()), QStringLiteral("success"));
                } else {
                    App::instance()->toast(tr("%1 was not saved: %2").arg(name, written.error()), QStringLiteral("error"));
                }
            });
    });
}

void AttachmentList::saveAll(const QString &folderOrUrl)
{
    if (m_savingAll || m_rows.isEmpty())
        return;
    const QDir folder(App::instance()->localPath(folderOrUrl));
    if (!folder.exists()) {
        App::instance()->toast(tr("The folder %1 does not exist.").arg(folder.absolutePath()), QStringLiteral("error"));
        return;
    }
    m_savingAll = true;
    emit savingAllChanged();

    // Every file is read first, then all are written in one job, so the summary covers them all.
    struct Batch {
        QVector<QString> names;
        QVector<std::optional<QByteArray>> bytes;
        int remaining = 0;
    };
    const auto batch = std::make_shared<Batch>();
    for (const Row &row : std::as_const(m_rows))
        batch->names.append(row.safeName);
    batch->bytes.resize(m_rows.size());
    batch->remaining = int(m_rows.size());
    const int generation = m_generation;

    const auto writeAll = [this, batch, folder, generation] {
        QtConcurrent::run([batch, folder] {
            struct Result {
                int saved = 0;
                int renamed = 0;
                QStringList failed;
            } result;
            for (qsizetype i = 0; i < batch->names.size(); ++i) {
                if (!batch->bytes[i]) {
                    result.failed.append(batch->names[i]);
                    continue;
                }
                const auto written = writeUniqueFile(folder, batch->names[i], *batch->bytes[i]);
                if (!written) {
                    result.failed.append(batch->names[i]);
                    continue;
                }
                ++result.saved;
                if (QFileInfo(*written).fileName() != batch->names[i])
                    ++result.renamed;
            }
            return std::make_tuple(result.saved, result.renamed, result.failed);
        }).then(this, [this, folder, generation](const std::tuple<int, int, QStringList> &result) {
            if (generation != m_generation)
                return;
            const auto &[saved, renamed, failed] = result;
            m_savingAll = false;
            emit savingAllChanged();
            rememberFolder(folder.absolutePath());
            QString message = (saved == 1 ? tr("Saved 1 file in %1.") : tr("Saved %1 files in %2.").arg(saved)).arg(folder.dirName());
            if (renamed > 0)
                message += u' ' + (renamed == 1 ? tr("1 got a number so that nothing was replaced.") : tr("%1 got a number so that nothing was replaced.").arg(renamed));
            if (!failed.isEmpty())
                message += u' ' + tr("Not saved: %1.").arg(failed.join(QStringLiteral(", ")));
            App::instance()->toast(message, failed.isEmpty() ? QStringLiteral("success") : QStringLiteral("error"));
        });
    };

    for (int row = 0; row < m_rows.size(); ++row) {
        setWorking(row, true);
        const QPointer<AttachmentList> self(this);
        m_session->readAttachment(m_rows.at(row).attachment.index, [self, generation, row, batch, writeAll](QByteArray bytes) {
            if (!self || self->m_generation != generation)
                return;
            self->setWorking(row, false);
            if (!bytes.isEmpty() || self->m_rows.at(row).attachment.size == 0)
                batch->bytes[row] = std::move(bytes);
            if (--batch->remaining == 0)
                writeAll();
        });
    }
}

QUrl AttachmentList::suggestedFolder() const
{
    QString folder = App::instance()->setting(FolderSetting).toString();
    if (folder.isEmpty() || !QDir(folder).exists())
        folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return QUrl::fromLocalFile(folder);
}

QUrl AttachmentList::suggestedUrl(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return suggestedFolder();
    return QUrl::fromLocalFile(QDir(suggestedFolder().toLocalFile()).absoluteFilePath(m_rows.at(row).safeName));
}

QVariantMap AttachmentList::info(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return {};
    const QModelIndex at = index(row);
    return {{QStringLiteral("name"), data(at, NameRole)},
            {QStringLiteral("safeName"), m_rows.at(row).safeName},
            {QStringLiteral("description"), data(at, DescriptionRole)},
            {QStringLiteral("typeLabel"), data(at, TypeLabelRole)},
            {QStringLiteral("iconName"), data(at, IconNameRole)},
            {QStringLiteral("sizeText"), data(at, SizeTextRole)},
            {QStringLiteral("viewable"), data(at, ViewableRole)}};
}

void AttachmentList::rememberFolder(const QString &folder)
{
    App::instance()->setSetting(FolderSetting, folder);
}

} // namespace lectern
