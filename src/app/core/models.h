// SPDX-License-Identifier: GPL-3.0-or-later
// List models behind the document sidebar: the outline and the annotations.
#pragma once

#include "core/document_session.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QtQml/qqmlregistration.h>

namespace lectern {

/// "highlight", "underline", "strikeout", "squiggly", "ink" or "note".
QString annotationKindName(AnnotationKind kind);

/// The outline of a document: its own when it has one, else one guessed from its headings.
/// Null session or a document that is not ready gives an empty list.
QVector<OutlineNode> outlineOf(const DocumentSession *session, bool *guessed = nullptr);

/// The outline as a list whose rows fold and unfold.
class OutlineModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// True when the document has no outline of its own and this one comes from its headings.
    Q_PROPERTY(bool guessed READ guessed NOTIFY sourceChanged)
    /// True while the text is still being read to find headings.
    Q_PROPERTY(bool pending READ pending NOTIFY sourceChanged)
    /// True while someone is looking at the outline. A document without an outline of its own
    /// then has all its text read so the headings can be found.
    Q_PROPERTY(bool wanted READ wanted WRITE setWanted NOTIFY wantedChanged)

public:
    enum Roles { TitleRole = Qt::UserRole + 1, PageRole, TopRole, DepthRole, HasChildrenRole, ExpandedRole, UriRole };

    using QAbstractListModel::QAbstractListModel;
    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    bool wanted() const { return m_wanted; }
    void setWanted(bool wanted);
    int count() const { return int(m_visible.size()); }
    bool guessed() const { return m_guessed; }
    bool pending() const { return m_pending; }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void toggle(int row);
    /// The last visible row that starts at or before a page: the section the reader is in.
    Q_INVOKABLE int rowFor(int page) const;

signals:
    void sessionChanged();
    void countChanged();
    void sourceChanged();
    void wantedChanged();

private:
    struct Entry {
        QString title;
        QString uri;
        int page = -1;
        double top = 0;
        int depth = 0;
        int descendants = 0;
        bool expanded = false;
    };
    void rebuild();
    void textProgressed();
    void flatten(const QVector<OutlineNode> &nodes, int depth);
    bool m_wanted = false;
    QVector<int> visibleUnder(int entry) const;

    QPointer<DocumentSession> m_session;
    QVector<Entry> m_entries; ///< Every node, parents before children.
    QVector<int> m_visible;   ///< Entries whose ancestors are all unfolded.
    bool m_guessed = false;
    bool m_pending = false;
};

/// A document's annotations in reading order.
class AnnotationModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles { IdRole = Qt::UserRole + 1, KindRole, PageRole, ColorRole, TextRole, QuoteRole, TopRole };

    using QAbstractListModel::QAbstractListModel;
    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    int count() const { return int(m_rows.size()); }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void sessionChanged();
    void countChanged();

private:
    void rebuild();
    QPointer<DocumentSession> m_session;
    QVector<Annotation> m_rows;
};

} // namespace lectern
