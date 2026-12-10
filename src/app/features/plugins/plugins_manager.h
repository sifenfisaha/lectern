// SPDX-License-Identifier: GPL-3.0-or-later
// Connects the Lua plugin host to the running app. Plugins act on the document in front, their
// commands join the command palette, and the Plugins page lists them, one row per plugin.
#pragma once

#include "plugins/host.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QSet>
#include <QTime>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

namespace lectern {

class DocumentSession;
class PdfView;

class PluginManager : public QAbstractListModel, private plugins::HostApi {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    /// Plugins that failed to load or were stopped.
    Q_PROPERTY(int failedCount READ failedCount NOTIFY countChanged)
    /// The reader's own plugins, in the data folder. Created on demand.
    Q_PROPERTY(QString userFolder READ userFolder CONSTANT)
    /// The plugins that come with Lectern. A scenario may point it elsewhere and reload.
    Q_PROPERTY(QString bundledFolder READ bundledFolder WRITE setBundledFolder NOTIFY bundledFolderChanged)
    /// When set, lectern.save_text writes into this folder instead of asking where. For scenarios.
    Q_PROPERTY(QString saveFolder MEMBER m_saveFolder NOTIFY saveFolderChanged)
    /// The commands whose shortcut works: { command, sequence }.
    Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY commandsChanged)
    /// The plugin.lua that createStarter() writes. The guide shows it.
    Q_PROPERTY(QString starterSource READ starterSource CONSTANT)
    /// Grows on every change to any row, log lines included. Bindings that call get() read it.
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    enum Roles {
        PluginIdRole = Qt::UserRole + 1,
        NameRole,
        VersionRole,
        AuthorRole,
        DescriptionRole,
        DirectoryRole,
        BundledRole,
        TurnedOnRole, ///< Not "enabled", which every Item already has.
        /// "ok", "off", "loadFailed", "failed", "tooLong" or "tooMuchMemory".
        StatusRole,
        ErrorRole,
        /// { id, title, shortcut, shortcutNote }. `shortcut` is set only when it works.
        CommandsRole,
        /// { time, message }, oldest first.
        LogRole,
    };

    static PluginManager *create(QQmlEngine *, QJSEngine *);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_rows.size()); }
    int failedCount() const;
    QString userFolder() const;
    QString bundledFolder() const { return m_bundledFolder; }
    void setBundledFolder(const QString &folder);
    QVariantList shortcuts() const;
    int revision() const { return m_revision; }
    static QString starterSource();

    /// Loads the plugins once the window is up. Called by PluginService.qml.
    Q_INVOKABLE void start();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void setEnabled(const QString &pluginId, bool enabled);
    Q_INVOKABLE void run(const QString &commandId);
    Q_INVOKABLE int indexOf(const QString &pluginId) const;
    /// Every role of a row, by role name. Empty when the row does not exist.
    Q_INVOKABLE QVariantMap get(int row) const;
    /// Writes a small working plugin into the reader's folder, reloads, and returns its id.
    Q_INVOKABLE QString createStarter();
    /// Whether the shell already uses a key combination, so a plugin may not take it.
    Q_INVOKABLE bool isReservedShortcut(const QString &sequence) const;

signals:
    void countChanged();
    void bundledFolderChanged();
    void saveFolderChanged();
    void commandsChanged();
    void revisionChanged();
    /// A plugin called lectern.show_panel. `html` is the start of the Markdown `text`, ready to
    /// show. `cut` says that the text goes on after it.
    void panelRequested(const QString &title, const QString &text, const QString &html, bool cut);
    /// A plugin called lectern.save_text and no saveFolder is set: ask the reader where.
    void saveRequested(const QString &suggestedName, const QString &text);

private:
    struct LogLine {
        QTime time;
        QString message;
    };
    struct Row {
        plugins::PluginInfo info;
        QString status;
        QVariantList commands;
    };

    PluginManager();

    // HostApi: the document in front and the app's services.
    QString documentPath() const override;
    QString documentTitle() const override;
    int pageCount() const override;
    PageIndex currentPage() const override;
    QString pageText(PageIndex page) const override;
    QString selectedText() const override;
    QVector<plugins::MarkedText> annotations() const override;
    void goToPage(PageIndex page) override;
    void notify(const QString &message) override;
    void setClipboard(const QString &text) override;
    void showPanel(const QString &title, const QString &text) override;
    void saveText(const QString &suggestedName, const QString &text) override;

    void load();
    void refresh();
    void appendLog(const QString &pluginId, const QString &message);
    void followView();
    void followSession(DocumentSession *session);
    void rememberAnnotations();
    void emitSelection();
    void annotationsChanged(int page);

    plugins::Host m_host;
    QString m_bundledFolder;
    QString m_saveFolder;
    bool m_started = false;
    bool m_loading = false;
    QVector<Row> m_rows;
    QSet<QString> m_loadFailures; ///< Plugins whose error came from loading rather than running.
    QHash<QString, QVector<LogLine>> m_logs;
    QVariantList m_shortcuts;
    int m_revision = 0;

    // The document plugins act on: the one in front, or the last one that was.
    QPointer<PdfView> m_view;
    QPointer<DocumentSession> m_session;
    QSet<QString> m_knownAnnotations; ///< Ids in m_session, to tell an added annotation apart.
    QTimer m_selectionTimer;
};

} // namespace lectern
