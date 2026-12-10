// SPDX-License-Identifier: GPL-3.0-or-later
// The application object the QML side talks to: open tabs, the library store, settings, and
// the small services every screen needs.
#pragma once

#include "core/document_session.h"
#include "store/store.h"

#include <QAbstractListModel>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

Q_MOC_INCLUDE("core/pdf_view.h")

namespace lectern {

class PdfView;

/// The open tabs. A tab is a document or one of the app's own pages.
class TabModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the application")
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    struct Tab {
        int key = 0;
        QString kind; ///< "document", "compare", "mindmap", or a page such as "home".
        DocumentSession *session = nullptr;
        DocumentSession *second = nullptr; ///< The right-hand document of a comparison.
        QVariantMap args;
    };
    enum Roles { KeyRole = Qt::UserRole + 1, KindRole, TitleRole, IconRole, SessionRole, SecondRole, ArgsRole, PathRole };

    using QAbstractListModel::QAbstractListModel;
    int count() const { return int(m_tabs.size()); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QVector<Tab> &tabs() const { return m_tabs; }
    int append(const Tab &tab);
    Tab take(int index);
    void move(int from, int to);
    void refresh(int index);
    Q_INVOKABLE QVariantMap get(int index) const;

signals:
    void countChanged();

private:
    QString titleOf(const Tab &tab) const;
    QVector<Tab> m_tabs;
};

class App : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(lectern::TabModel *tabs READ tabs CONSTANT)
    Q_PROPERTY(int currentTab READ currentTab WRITE setCurrentTab NOTIFY currentTabChanged)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(bool recolorPages READ recolorPages WRITE setRecolorPages NOTIFY themeChanged)
    Q_PROPERTY(bool focusMode READ focusMode WRITE setFocusMode NOTIFY focusModeChanged)
    Q_PROPERTY(lectern::PdfView *activeView READ activeView WRITE setActiveView NOTIFY activeViewChanged)
    Q_PROPERTY(lectern::DocumentSession *activeSession READ activeSession NOTIFY activeViewChanged)
    Q_PROPERTY(QVariantList library READ library NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList extraCommands READ extraCommands NOTIFY extraCommandsChanged)
    /// Small counts shown on the rail's page buttons, by page kind: {"flashcards": 12}.
    Q_PROPERTY(QVariantMap badges READ badges NOTIFY badgesChanged)
    Q_PROPERTY(QString version READ version CONSTANT)

public:
    static App *instance();
    static App *create(QQmlEngine *, QJSEngine *);
    /// Closes the library and the open documents. Called once, after the interface is gone and
    /// while the application object still exists.
    static void shutdown();

    TabModel *tabs() { return &m_tabs; }
    int currentTab() const { return m_currentTab; }
    void setCurrentTab(int index);

    /// "light", "dark", "sepia", "contrast", or "system" to follow the desktop. A new reader starts in "dark".
    QString theme() const { return m_theme; }
    void setTheme(const QString &theme);
    /// Whether dark, sepia and high-contrast themes also recolour the pages.
    bool recolorPages() const { return m_recolorPages; }
    void setRecolorPages(bool recolor);
    bool focusMode() const { return m_focusMode; }
    void setFocusMode(bool focus);
    PdfView *activeView() const { return m_activeView; }
    void setActiveView(PdfView *view);
    DocumentSession *activeSession() const;
    QString version() const;

    /// The library store. Null only if the database could not be opened.
    store::Store *store() const { return m_store.get(); }
    /// The store's id of an open document, or 0 while it is still loading.
    Q_INVOKABLE qint64 docId(lectern::DocumentSession *session) const;
    /// The session of an open document, or null.
    DocumentSession *sessionFor(const QString &path) const { return m_sessions.value(path).session; }

    /// Restores the tabs of the last run and opens the files named on the command line.
    Q_INVOKABLE void start();
    void setStartupFiles(const QStringList &files) { m_startupFiles = files; }

    /// Opens a PDF in a tab, or switches to its tab. Accepts a path or a file URL.
    Q_INVOKABLE void openFile(const QString &pathOrUrl, int page = -1);
    /// Opens one of the app's pages ("home", "stats", "flashcards", "graph", "plugins",
    /// "settings"), or switches to it.
    Q_INVOKABLE void openPage(const QString &kind);
    /// Opens the mind map of an open document.
    Q_INVOKABLE void openMindMap(lectern::DocumentSession *session);
    /// Opens two PDFs side by side.
    Q_INVOKABLE void openCompare(const QString &leftPath, const QString &rightPath);
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void moveTab(int from, int to);
    /// Switches to the tab that shows a document and jumps to a place in it.
    Q_INVOKABLE void showInDocument(lectern::DocumentSession *session, int page, double top = 0.0);
    /// Opens a file like openFile() and shows one panel of its sidebar: "outline", "pages",
    /// "annotations", "search", "attachments" or "signatures".
    Q_INVOKABLE void openFileAt(const QString &pathOrUrl, const QString &panel);
    /// The panel openFileAt() asked for, handed out once. A document page asks when it appears.
    Q_INVOKABLE QString takePanelRequest(lectern::DocumentSession *session);

    /// Where the reader left a document: page, offset, zoom, zoomMode, viewMode.
    Q_INVOKABLE QVariantMap viewState(lectern::DocumentSession *session) const;
    Q_INVOKABLE void saveViewState(lectern::DocumentSession *session, const QVariantMap &state);
    Q_INVOKABLE QVariant setting(const QString &key, const QVariant &fallback = {}) const;
    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);

    /// The documents the reader has opened, most recent first: id, path, title, author,
    /// pageCount, lastOpened, progress (0 to 1), seconds read, and whether the file exists.
    QVariantList library() const;
    Q_INVOKABLE void removeFromLibrary(qint64 docId);

    /// The page colours of a theme ("light", "dark", "sepia", "contrast"): paper, ink, amount,
    /// chroma, contrast and pictureDim.
    Q_INVOKABLE QVariantMap pageTheme(const QString &name) const;
    /// The URL of a QML file of a feature folder ("features/stats/StatsPage.qml"), or an empty
    /// URL when this build leaves the feature out.
    Q_INVOKABLE QUrl featureUrl(const QString &file) const;

    /// Commands that features add to the command palette. Each is a map with an id, a title and
    /// optionally an icon and a shortcut. A source replaces its own earlier list.
    QVariantList extraCommands() const;
    Q_INVOKABLE void setExtraCommands(const QString &source, const QVariantList &commands);
    QVariantMap badges() const { return m_badges; }
    /// Shows `count` on the rail button of a page kind. Zero removes it.
    Q_INVOKABLE void setBadge(const QString &kind, int count);
    /// Called by the command palette. The feature that added the command listens for
    /// extraCommandInvoked.
    Q_INVOKABLE void runExtraCommand(const QString &id);
    /// Asks the document in front to do something by name: "find", "speak", "goto", "compare".
    /// The command palette uses it.
    Q_INVOKABLE void documentCommand(const QString &name);
    /// Tells listeners that reading time was written to the store.
    void noteReadingRecorded();
    /// Asks the flashcard feature to open its editor with a quote from a document.
    Q_INVOKABLE void requestFlashcard(lectern::DocumentSession *session, int page, const QString &quote);

    /// The image source of a small picture of a page of a file, for an Image item.
    Q_INVOKABLE QString thumbnail(const QString &path, int page = 0) const;
    /// Opens a web or mail link in the desktop's browser. Other kinds of link are refused.
    Q_INVOKABLE void openUrl(const QUrl &url);
    /// The address openUrl would hand to the browser, as it is sent: every character outside
    /// ASCII is encoded, so nothing in it can change how the rest reads. Empty for a link that
    /// openUrl refuses.
    Q_INVOKABLE QString addressToOpen(const QUrl &url) const;
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE QString clipboardText() const;
    /// Writes text to a file. Returns false when the file cannot be written.
    Q_INVOKABLE bool writeTextFile(const QString &pathOrUrl, const QString &text);
    /// Opens a file or folder with the desktop's default app.
    Q_INVOKABLE void openExternally(const QString &pathOrUrl);
    Q_INVOKABLE void toast(const QString &message, const QString &kind = QStringLiteral("info"));
    /// The character of a Phosphor icon, by its name ("book-open").
    Q_INVOKABLE QString glyph(const QString &icon) const;
    Q_INVOKABLE QString localPath(const QString &pathOrUrl) const;
    Q_INVOKABLE QString fileName(const QString &path) const;
    /// "2 h 5 min", "12 min", "40 s".
    Q_INVOKABLE QString formatDuration(qint64 seconds) const;
    /// "Today", "Yesterday", "3 days ago", or a date.
    Q_INVOKABLE QString formatWhen(const QDateTime &when) const;
    Q_INVOKABLE QString dataDirectory() const;

signals:
    void currentTabChanged();
    void themeChanged();
    void focusModeChanged();
    void activeViewChanged();
    void libraryChanged();
    void settingChanged(const QString &key);
    void toastRequested(const QString &message, const QString &kind);
    /// Asks the tab showing `session` to jump to a place.
    void showRequested(lectern::DocumentSession *session, int page, double top);
    void panelRequested(lectern::DocumentSession *session, const QString &panel);
    void documentOpened(lectern::DocumentSession *session);
    void documentClosed(lectern::DocumentSession *session);
    void extraCommandsChanged();
    void badgesChanged();
    void documentCommandRequested(const QString &name);
    /// Reading time was added to the store. Screens that show stats refresh.
    void readingRecorded();
    void extraCommandInvoked(const QString &id);
    void flashcardRequested(lectern::DocumentSession *session, int page, const QString &quote);

private:
    explicit App(QObject *parent = nullptr);
    struct Shared {
        DocumentSession *session = nullptr;
        int users = 0;
    };
    DocumentSession *acquire(const QString &path);
    void release(DocumentSession *session);
    void registerDocument(DocumentSession *session);
    int addTab(const TabModel::Tab &tab);
    void saveTabs();
    void loadGlyphs();

    std::unique_ptr<store::Store> m_store;
    TabModel m_tabs;
    int m_currentTab = -1;
    int m_nextKey = 1;
    QHash<QString, Shared> m_sessions;
    QHash<DocumentSession *, qint64> m_docIds;
    QHash<DocumentSession *, int> m_pendingPage; ///< Where to jump once a document has loaded.
    QString m_theme = QStringLiteral("dark");
    bool m_recolorPages = true;
    bool m_focusMode = false;
    bool m_started = false;
    PdfView *m_activeView = nullptr;
    QStringList m_startupFiles;
    QHash<QString, QString> m_glyphs;
    QMap<QString, QVariantList> m_extraCommands;
    QVariantMap m_badges;
    QHash<DocumentSession *, QString> m_panelRequests;
    QTimer m_saveTabsTimer;
};

} // namespace lectern
