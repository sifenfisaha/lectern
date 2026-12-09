// SPDX-License-Identifier: GPL-3.0-or-later
// Find in document: runs a query over the text as it is read, lists the matches, and marks
// them on the page.
#pragma once

#include "core/document_session.h"
#include "search/search.h"

#include <QAbstractListModel>
#include <QColor>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <optional>

Q_MOC_INCLUDE("core/pdf_view.h")

namespace lectern {

class PdfView;

class SearchController : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(lectern::DocumentSession *session READ session WRITE setSession NOTIFY sessionChanged)
    Q_PROPERTY(lectern::PdfView *view READ view WRITE setView NOTIFY viewChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool caseSensitive READ caseSensitive WRITE setCaseSensitive NOTIFY optionsChanged)
    Q_PROPERTY(bool wholeWord READ wholeWord WRITE setWholeWord NOTIFY optionsChanged)
    /// Treats the query as a regular expression.
    Q_PROPERTY(bool regex READ regex WRITE setRegex NOTIFY optionsChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// The row of the match in focus, or -1.
    Q_PROPERTY(int current READ current NOTIFY currentChanged)
    /// True while pages are still being searched.
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    /// Why the query cannot run, for example an invalid regular expression. Empty when it can.
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    /// True when the list stopped at its limit and more matches exist.
    Q_PROPERTY(bool truncated READ truncated NOTIFY countChanged)
    Q_PROPERTY(QColor matchColor MEMBER m_matchColor NOTIFY colorsChanged)
    Q_PROPERTY(QColor currentColor MEMBER m_currentColor NOTIFY colorsChanged)

public:
    enum Roles { PageRole = Qt::UserRole + 1, BeforeRole, MatchRole, AfterRole };

    explicit SearchController(QObject *parent = nullptr);
    ~SearchController() override;

    DocumentSession *session() const { return m_session; }
    void setSession(DocumentSession *session);
    PdfView *view() const { return m_view; }
    void setView(PdfView *view);
    QString query() const { return m_query; }
    void setQuery(const QString &query);
    bool caseSensitive() const { return m_options.caseSensitive; }
    void setCaseSensitive(bool on);
    bool wholeWord() const { return m_options.wholeWord; }
    void setWholeWord(bool on);
    bool regex() const { return m_options.regex; }
    void setRegex(bool on);
    int count() const { return int(m_matches.size()); }
    int current() const { return m_current; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    bool truncated() const { return m_truncated; }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    /// Puts a match in focus and scrolls to it.
    Q_INVOKABLE void activate(int row);
    /// Forgets the query and removes the marks.
    Q_INVOKABLE void clear();

signals:
    void sessionChanged();
    void viewChanged();
    void queryChanged();
    void optionsChanged();
    void countChanged();
    void currentChanged();
    void busyChanged();
    void errorChanged();
    void colorsChanged();

private:
    struct Match {
        TextRange range;
        search::Snippet snippet;
    };
    void restart();
    void work();
    void searchPage(PageIndex page);
    void pageIndexed(int page);
    void setCurrent(int row, bool reveal);
    void setBusy(bool busy);
    void updateMarks();

    QPointer<DocumentSession> m_session;
    QPointer<PdfView> m_view;
    QString m_query;
    search::Options m_options;
    std::optional<search::Pattern> m_pattern;
    QVector<Match> m_matches; ///< In reading order.
    int m_current = -1;
    int m_nextPage = 0;
    bool m_busy = false;
    bool m_truncated = false;
    bool m_pickFirst = false; ///< A fresh query still has to choose its first match.
    bool m_marksDirty = false;
    QString m_error;
    QColor m_matchColor = QColor(0xff, 0xd4, 0x3b);
    QColor m_currentColor = QColor(0xff, 0x92, 0x2b);
    QTimer m_debounce;
    QTimer m_worker;
};

} // namespace lectern
