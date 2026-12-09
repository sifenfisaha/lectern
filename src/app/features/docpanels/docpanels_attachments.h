// SPDX-License-Identifier: GPL-3.0-or-later
// The files attached to a document, as a list the sidebar shows, and what the reader can do with
// each: view it, save it, or hand it to another app.
#pragma once

#include "core/document_session.h"
#include "docpanels_files.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

namespace lectern {

class AttachmentList : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// "2 files, 14 KB".
    Q_PROPERTY(QString summary READ summary NOTIFY countChanged)
    /// True while "Save all" runs.
    Q_PROPERTY(bool savingAll READ savingAll NOTIFY savingAllChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        DescriptionRole,
        TypeLabelRole,
        IconNameRole,
        SizeTextRole,
        ViewableRole, ///< Lectern shows it itself, rather than another app.
        WorkingRole,  ///< Its bytes are being read or written.
    };

    using QAbstractListModel::QAbstractListModel;
    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    int count() const { return int(m_rows.size()); }
    QString summary() const;
    bool savingAll() const { return m_savingAll; }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// Opens a PDF in a tab and a text or a picture in the preview (previewReady). Anything else
    /// asks first (confirmOpen), because an attachment can be a program.
    Q_INVOKABLE void view(int row);
    /// Hands the file to the desktop's app for its type. Call only after the reader confirmed.
    Q_INVOKABLE void openExternally(int row);
    /// Writes the file to `pathOrUrl`. Without `replace`, an existing file is left alone and
    /// conflict() asks what to do.
    Q_INVOKABLE void saveAs(int row, const QString &pathOrUrl, bool replace = false);
    /// Writes the file into the folder of `pathOrUrl` under a free name: "notes (2).txt".
    Q_INVOKABLE void saveBeside(int row, const QString &pathOrUrl);
    /// Writes every file into a folder. Names that are taken get a number, nothing is replaced.
    Q_INVOKABLE void saveAll(const QString &folderOrUrl);
    /// Where "Save as" starts: the last folder used, else Downloads, and the file's safe name.
    Q_INVOKABLE QUrl suggestedUrl(int row) const;
    Q_INVOKABLE QUrl suggestedFolder() const;
    /// name, safeName, description, typeLabel, sizeText, iconName and viewable of a row, for dialogs.
    Q_INVOKABLE QVariantMap info(int row) const;

signals:
    void sessionChanged();
    void countChanged();
    void savingAllChanged();
    /// kind ("text" or "image"), row, name, typeLabel, sizeText, iconName, and text, monospace and
    /// truncated for text, or source (a file URL) for an image.
    void previewReady(const QVariantMap &preview);
    /// `mismatched` when the bytes are not what the file claims to be, such as a ".txt" of binary.
    void confirmOpen(int row, bool mismatched);
    /// Something already exists at `path`.
    void conflict(int row, const QString &path);

private:
    struct Row {
        Attachment attachment;
        docpanels::FileType type;
        QString safeName;
    };
    void rebuild();
    void setWorking(int row, bool working);
    /// Reads a row's bytes, then runs `done` on this thread. Nothing runs if the list changed.
    void withBytes(int row, std::function<void(const QByteArray &)> done);
    /// A folder private to this document and attachment, under the cache.
    QString cacheFolder(int row) const;
    void rememberFolder(const QString &folder);

    QPointer<DocumentSession> m_session;
    QVector<Row> m_rows;
    QSet<int> m_working;
    int m_generation = 0;
    bool m_savingAll = false;
};

} // namespace lectern
