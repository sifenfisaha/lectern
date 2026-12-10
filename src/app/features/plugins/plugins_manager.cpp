// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugins_manager.h"

#include "core/app.h"
#include "core/document_session.h"
#include "core/models.h"
#include "core/pdf_view.h"
#include "core/render_service.h"
#include "core/text_index.h"
#include "plugins/panel.h"
#include "text/page_text.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QKeySequence>
#include <QQmlEngine>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>

#include <chrono>
#include <future>

using namespace Qt::StringLiterals;

namespace lectern {

namespace {

constexpr auto kCommandPrefix = QLatin1StringView("plugin:");
constexpr qsizetype kLogLines = 200;
// How long a plugin's page_text waits for a page nobody has read yet. Text takes milliseconds
// per page; the wait counts against the plugin's half second.
constexpr auto kTextWait = std::chrono::milliseconds(250);

// Keys the shell binds in Main.qml and DocumentPage.qml, and the text editing keys. A plugin
// taking one would make both shortcuts ambiguous, and neither would fire. tests/ui/plugins.qml
// checks that every key the shell binds is listed.
const QStringList kReservedShortcuts = {
    u"Ctrl+O"_s, u"Ctrl+W"_s, u"Ctrl+K"_s, u"Ctrl+Shift+P"_s, u"Ctrl+,"_s, u"F11"_s,
    u"Ctrl+Tab"_s, u"Ctrl+Shift+Tab"_s, u"Ctrl+PgDown"_s, u"Ctrl+PgUp"_s,
    u"Alt+1"_s, u"Alt+2"_s, u"Alt+3"_s, u"Alt+4"_s, u"Alt+5"_s, u"Alt+6"_s, u"Alt+7"_s, u"Alt+8"_s, u"Alt+9"_s,
    u"Ctrl+F"_s, u"F3"_s, u"Shift+F3"_s, u"Ctrl+G"_s, u"Ctrl+="_s, u"Ctrl++"_s, u"Ctrl+-"_s, u"Ctrl+0"_s,
    u"Ctrl+1"_s, u"Ctrl+2"_s, u"Ctrl+3"_s, u"Alt+Left"_s, u"Alt+Right"_s, u"Ctrl+B"_s, u"Ctrl+Z"_s,
    u"Ctrl+Shift+Z"_s, u"Ctrl+Y"_s, u"Ctrl+C"_s, u"Ctrl+H"_s, u"Ctrl+E"_s, u"Ctrl+Shift+R"_s, u"Ctrl+S"_s,
    u"Ctrl+A"_s, u"Ctrl+V"_s, u"Ctrl+X"_s, u"Ctrl+Q"_s,
};

QKeySequence parseKeys(const QString &text)
{
    return QKeySequence::fromString(text, QKeySequence::PortableText);
}

const QList<QKeySequence> &reservedKeys()
{
    static const QList<QKeySequence> keys = [] {
        QList<QKeySequence> parsed;
        for (const QString &text : kReservedShortcuts)
            parsed.append(parseKeys(text));
        return parsed;
    }();
    return keys;
}

QString statusOf(const plugins::PluginInfo &info, bool failedToLoad)
{
    switch (info.stop) {
    case plugins::Stop::None: return info.enabled ? u"ok"_s : u"off"_s;
    case plugins::Stop::RanTooLong: return u"tooLong"_s;
    case plugins::Stop::OutOfMemory: return u"tooMuchMemory"_s;
    case plugins::Stop::Error: break;
    }
    return failedToLoad ? u"loadFailed"_s : u"failed"_s;
}

// Why a declared shortcut cannot be used, or an empty string when it can.
QString shortcutProblem(const QString &declared, const QKeySequence &keys, const QHash<QKeySequence, QString> &taken)
{
    if (keys.count() != 1 || keys[0].key() == Qt::Key_unknown)
        return PluginManager::tr("%1 is not a key combination").arg(declared);
    const Qt::Key key = keys[0].key();
    const bool functionKey = key >= Qt::Key_F1 && key <= Qt::Key_F35;
    if (!functionKey && !(keys[0].keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
        return PluginManager::tr("%1 needs Ctrl or Alt").arg(declared);
    if (reservedKeys().contains(keys))
        return PluginManager::tr("%1 is taken by Lectern").arg(keys.toString(QKeySequence::NativeText));
    if (const auto owner = taken.constFind(keys); owner != taken.cend())
        return PluginManager::tr("%1 is taken by %2").arg(keys.toString(QKeySequence::NativeText), *owner);
    return {};
}

// Qt's Markdown leaves paragraphs touching. Spaced like the rest of the app, a panel reads better.
QString panelHtml(const QString &markdown)
{
    QTextDocument document;
    plugins::readPanelMarkdown(document, markdown);
    QTextCursor cursor(&document);
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat format = block.blockFormat();
        format.setTopMargin(format.headingLevel() > 0 ? 14 : 0);
        format.setBottomMargin(block.textList() ? 4 : 10);
        format.setLineHeight(135, QTextBlockFormat::ProportionalHeight);
        cursor.setPosition(block.position());
        cursor.setBlockFormat(format);
    }
    return document.toHtml();
}

} // namespace

PluginManager *PluginManager::create(QQmlEngine *, QJSEngine *)
{
    return new PluginManager;
}

PluginManager::PluginManager()
    : m_host(this, App::instance()->dataDirectory() + u"/plugins.json"_s)
{
    // An installed build keeps its plugins next to the program; a build tree uses the sources.
    const QString installed = QCoreApplication::applicationDirPath() + u"/../share/lectern/plugins"_s;
    m_bundledFolder = QFileInfo(installed).isDir() ? QDir::cleanPath(installed) : QStringLiteral(LECTERN_SOURCE_DIR "/plugins");

    connect(&m_host, &plugins::Host::pluginsChanged, this, &PluginManager::refresh);
    connect(&m_host, &plugins::Host::commandsChanged, this, &PluginManager::refresh);
    connect(&m_host, &plugins::Host::logged, this, &PluginManager::appendLog);

    App *app = App::instance();
    connect(app, &App::extraCommandInvoked, this, [this](const QString &id) {
        if (id.startsWith(kCommandPrefix))
            run(id.mid(kCommandPrefix.size()));
    });
    connect(app, &App::documentOpened, this, [this](DocumentSession *session) {
        m_host.emitEvent(u"document_opened"_s, {{u"path"_s, session->path()},
                                                 {u"title"_s, session->title()},
                                                 {u"page_count"_s, session->pageCount()}});
    });
    connect(app, &App::documentClosed, this, [this](DocumentSession *session) {
        m_host.emitEvent(u"document_closed"_s, {{u"path"_s, session->path()}, {u"title"_s, session->title()}});
    });
    connect(app, &App::activeViewChanged, this, &PluginManager::followView);

    // A drag changes the selection on every mouse move. Plugins hear about it once it rests.
    m_selectionTimer.setSingleShot(true);
    m_selectionTimer.setInterval(150);
    connect(&m_selectionTimer, &QTimer::timeout, this, &PluginManager::emitSelection);
}

// ---- The model ---------------------------------------------------------------------------

int PluginManager::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant PluginManager::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Row &row = m_rows.at(index.row());
    const plugins::PluginInfo &info = row.info;
    switch (role) {
    case PluginIdRole: return info.id;
    case NameRole: return info.name;
    case VersionRole: return info.version;
    case AuthorRole: return info.author;
    case DescriptionRole: return info.description;
    case DirectoryRole: return info.directory;
    case BundledRole: return info.directory.startsWith(QDir(m_bundledFolder).absolutePath() + u'/');
    case TurnedOnRole: return info.enabled;
    case StatusRole: return row.status;
    case ErrorRole: return info.error;
    case CommandsRole: return row.commands;
    case LogRole: {
        QVariantList lines;
        for (const LogLine &line : m_logs.value(info.id))
            lines.append(QVariantMap{{u"time"_s, line.time.toString(u"HH:mm:ss"_s)}, {u"message"_s, line.message}});
        return lines;
    }
    }
    return {};
}

QHash<int, QByteArray> PluginManager::roleNames() const
{
    return {{PluginIdRole, "pluginId"},       {NameRole, "name"},       {VersionRole, "version"},
            {AuthorRole, "author"},           {DescriptionRole, "description"}, {DirectoryRole, "directory"},
            {BundledRole, "bundled"},         {TurnedOnRole, "turnedOn"}, {StatusRole, "status"},
            {ErrorRole, "error"},             {CommandsRole, "commands"}, {LogRole, "log"}};
}

QVariantMap PluginManager::get(int row) const
{
    QVariantMap map;
    if (row < 0 || row >= m_rows.size())
        return map;
    const QHash<int, QByteArray> names = roleNames();
    for (auto name = names.cbegin(); name != names.cend(); ++name)
        map.insert(QString::fromLatin1(name.value()), data(index(row), name.key()));
    return map;
}

int PluginManager::failedCount() const
{
    return int(std::ranges::count_if(m_rows, [](const Row &row) { return !row.info.error.isEmpty(); }));
}

QString PluginManager::userFolder() const
{
    const QString folder = App::instance()->dataDirectory() + u"/plugins"_s;
    QDir().mkpath(folder);
    return folder;
}

void PluginManager::setBundledFolder(const QString &folder)
{
    if (m_bundledFolder == folder)
        return;
    m_bundledFolder = folder;
    emit bundledFolderChanged();
}

QVariantList PluginManager::shortcuts() const
{
    return m_shortcuts;
}

int PluginManager::indexOf(const QString &pluginId) const
{
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).info.id == pluginId)
            return int(i);
    }
    return -1;
}

bool PluginManager::isReservedShortcut(const QString &sequence) const
{
    return reservedKeys().contains(parseKeys(sequence));
}

// ---- Loading and running -----------------------------------------------------------------

void PluginManager::start()
{
    if (m_started)
        return;
    m_started = true;
    followView();
    // After the first frame: a plugin may take up to half a second to load.
    QTimer::singleShot(0, this, [this] {
        load();
        QStringList broken;
        for (const Row &row : std::as_const(m_rows)) {
            if (row.info.enabled && !row.info.error.isEmpty())
                broken.append(row.info.name);
        }
        if (broken.size() == 1)
            App::instance()->toast(tr("The plugin “%1” could not start. Open Plugins to see why.").arg(broken.first()), u"error"_s);
        else if (broken.size() > 1)
            App::instance()->toast(tr("%1 plugins could not start. Open Plugins to see why.").arg(broken.size()), u"error"_s);
    });
}

void PluginManager::load()
{
    m_loading = true;
    m_logs.clear();
    // The reader's folder first: a copy of a bundled plugin there replaces the bundled one.
    m_host.load({userFolder(), m_bundledFolder});
    m_loading = false;
    m_loadFailures.clear();
    for (const plugins::PluginInfo &info : m_host.plugins()) {
        if (!info.error.isEmpty())
            m_loadFailures.insert(info.id);
    }
    refresh();
}

void PluginManager::reload()
{
    load();
    const int failed = failedCount();
    if (count() == 0)
        App::instance()->toast(tr("No plugins found"));
    else if (failed == 0)
        App::instance()->toast(count() == 1 ? tr("Reloaded 1 plugin") : tr("Reloaded %1 plugins").arg(count()), u"success"_s);
    else
        App::instance()->toast(failed == 1 ? tr("Reloaded. 1 plugin has a problem.") : tr("Reloaded. %1 plugins have a problem.").arg(failed),
                               u"error"_s);
}

void PluginManager::setEnabled(const QString &pluginId, bool enabled)
{
    m_host.setEnabled(pluginId, enabled);
}

void PluginManager::run(const QString &commandId)
{
    m_host.run(commandId);
}

QString PluginManager::starterSource()
{
    return uR"(-- A starter plugin. Change it, save, and press Reload on the Plugins page.
return {
  name = "My plugin",
  version = "0.1",
  description = "Says which page you are on.",
  author = "Me",
  commands = {
    {
      id = "where",
      title = "Where am I?",
      shortcut = "Ctrl+Alt+M",
      run = function()
        local page = lectern.current_page()
        if not page then
          lectern.notify("Open a document first.")
          return
        end
        lectern.notify(string.format("Page %d of %d", page, lectern.page_count()))
      end,
    },
  },
  on = {
    document_opened = function(event)
      lectern.log("Opened " .. event.title)
    end,
  },
}
)"_s;
}

QString PluginManager::createStarter()
{
    QString id = u"my-plugin"_s;
    for (int n = 2; QFileInfo::exists(userFolder() + u'/' + id); ++n)
        id = u"my-plugin-%1"_s.arg(n);
    const QString folder = userFolder() + u'/' + id;
    QDir().mkpath(folder);
    if (!App::instance()->writeTextFile(folder + u"/plugin.lua"_s, starterSource())) {
        App::instance()->toast(tr("Could not write to %1").arg(folder), u"error"_s);
        return {};
    }
    load();
    return id;
}

void PluginManager::refresh()
{
    if (m_loading)
        return; // load() refreshes once it is done.

    QHash<QString, QVariantList> commands;
    QHash<QKeySequence, QString> taken;
    QVariantList shortcuts;
    QVariantList palette;
    const QVector<plugins::PluginInfo> infos = m_host.plugins();
    const auto nameOf = [&infos](const QString &pluginId) {
        const auto info = std::ranges::find(infos, pluginId, &plugins::PluginInfo::id);
        return info == infos.cend() ? pluginId : info->name;
    };
    for (const plugins::Command &command : m_host.commands()) {
        QString shortcut;
        QString note;
        if (!command.shortcut.isEmpty()) {
            const QKeySequence keys = parseKeys(command.shortcut);
            note = shortcutProblem(command.shortcut, keys, taken);
            if (note.isEmpty()) {
                shortcut = keys.toString(QKeySequence::NativeText);
                taken.insert(keys, nameOf(command.pluginId));
                shortcuts.append(QVariantMap{{u"command"_s, command.id}, {u"sequence"_s, keys.toString(QKeySequence::PortableText)}});
            }
        }
        commands[command.pluginId].append(QVariantMap{
            {u"id"_s, command.id}, {u"title"_s, command.title}, {u"shortcut"_s, shortcut}, {u"shortcutNote"_s, note}});
        palette.append(QVariantMap{{u"id"_s, QString(kCommandPrefix + command.id)},
                                   {u"title"_s, command.title},
                                   {u"icon"_s, u"puzzle-piece"_s},
                                   {u"shortcut"_s, shortcut}});
    }

    QVector<Row> rows;
    rows.reserve(infos.size());
    for (const plugins::PluginInfo &info : infos)
        rows.append({info, statusOf(info, m_loadFailures.contains(info.id)), commands.value(info.id)});

    // A plugin that stops while the reader works says so once. Load failures show on the page.
    for (const Row &row : std::as_const(rows)) {
        const int before = indexOf(row.info.id);
        if (before >= 0 && m_rows.at(before).info.error.isEmpty() && !row.info.error.isEmpty()
            && !m_loadFailures.contains(row.info.id)) {
            const QString message = row.status == u"tooLong"_s
                ? tr("The plugin “%1” ran too long, so Lectern stopped it.").arg(row.info.name)
                : row.status == u"tooMuchMemory"_s
                ? tr("The plugin “%1” used too much memory, so Lectern stopped it.").arg(row.info.name)
                : tr("The plugin “%1” stopped after an error: %2").arg(row.info.name, row.info.error);
            App::instance()->toast(message, u"error"_s);
        }
    }

    const bool sameRows = rows.size() == m_rows.size()
        && std::ranges::equal(rows, m_rows, {}, [](const Row &row) { return row.info.id; }, [](const Row &row) { return row.info.id; });
    const int oldCount = count();
    const int oldFailed = failedCount();
    if (sameRows) {
        // In place, so the switches and the selection on the page keep their state.
        m_rows = std::move(rows);
        if (!m_rows.isEmpty())
            emit dataChanged(index(0), index(int(m_rows.size()) - 1));
    } else {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }
    if (count() != oldCount || failedCount() != oldFailed)
        emit countChanged();

    if (shortcuts != m_shortcuts) {
        m_shortcuts = shortcuts;
        emit commandsChanged();
    }
    App::instance()->setExtraCommands(u"plugins"_s, palette);
    ++m_revision;
    emit revisionChanged();
}

void PluginManager::appendLog(const QString &pluginId, const QString &message)
{
    if (pluginId.isEmpty()) {
        qWarning("Plugins: %s", qPrintable(message));
        return;
    }
    QVector<LogLine> &lines = m_logs[pluginId];
    lines.append({QTime::currentTime(), message});
    if (lines.size() > kLogLines)
        lines.remove(0, lines.size() - kLogLines);
    if (const int row = indexOf(pluginId); row >= 0)
        emit dataChanged(index(row), index(row), {LogRole});
    ++m_revision;
    emit revisionChanged();
}

// ---- Events ------------------------------------------------------------------------------

void PluginManager::followView()
{
    // Plugins act on the last document the reader had in front, so a command run from the
    // Plugins page or the library still finds it. A view that was closed reads as null.
    PdfView *view = App::instance()->activeView();
    if (!view)
        view = m_view;
    if (m_view)
        m_view->disconnect(this);
    m_view = view;
    followSession(view ? view->session() : nullptr);
    if (!view)
        return;
    connect(view, &PdfView::sessionChanged, this, [this] { followSession(m_view->session()); });
    connect(view, &PdfView::currentPageChanged, this,
            [this] { m_host.emitEvent(u"page_changed"_s, {{u"page"_s, m_view->currentPage()}}); });
    connect(view, &PdfView::selectionChanged, this, [this] { m_selectionTimer.start(); });
}

void PluginManager::followSession(DocumentSession *session)
{
    if (session == m_session)
        return;
    if (m_session)
        m_session->disconnect(this);
    m_session = session;
    rememberAnnotations();
    if (!session)
        return;
    connect(session, &DocumentSession::annotationsReset, this, &PluginManager::rememberAnnotations);
    connect(session, &DocumentSession::annotationsChanged, this, &PluginManager::annotationsChanged);
}

void PluginManager::rememberAnnotations()
{
    m_knownAnnotations.clear();
    if (!m_session)
        return;
    for (const Annotation &annotation : m_session->annotations())
        m_knownAnnotations.insert(annotation.id);
}

void PluginManager::emitSelection()
{
    QVariantMap payload;
    if (m_view && m_view->hasSelection())
        payload = {{u"text"_s, m_view->selectedText()}, {u"page"_s, m_view->selectionPage()}};
    m_host.emitEvent(u"selection_changed"_s, payload);
}

void PluginManager::annotationsChanged(int page)
{
    QVector<QVariantMap> added;
    for (const Annotation &annotation : m_session->annotationsOn(page)) {
        if (m_knownAnnotations.contains(annotation.id))
            continue;
        QVariantMap mark{{u"kind"_s, annotationKindName(annotation.kind)},
                         {u"page"_s, annotation.page},
                         {u"text"_s, annotation.text},
                         {u"quote"_s, m_session->quote(annotation.id)}};
        if (annotation.color.isValid())
            mark.insert(u"color"_s, annotation.color.name(QColor::HexRgb));
        added.append({{u"annotation"_s, mark}});
    }
    rememberAnnotations();
    for (const QVariantMap &payload : std::as_const(added))
        m_host.emitEvent(u"annotation_added"_s, payload);
}

// ---- HostApi -----------------------------------------------------------------------------

QString PluginManager::documentPath() const
{
    return m_session ? m_session->path() : QString();
}

QString PluginManager::documentTitle() const
{
    return m_session ? m_session->title() : QString();
}

int PluginManager::pageCount() const
{
    return m_session && m_session->status() == DocumentSession::Status::Ready ? m_session->pageCount() : 0;
}

PageIndex PluginManager::currentPage() const
{
    return m_view ? m_view->currentPage() : -1;
}

QString PluginManager::pageText(PageIndex page) const
{
    TextIndex *text = m_session ? m_session->text() : nullptr;
    if (!text)
        return {};
    if (const PageTextPtr full = text->page(page))
        return full->text;
    if (const PageTextPtr slim = text->slim(page))
        return slim->text;

    // Nobody has read this page yet. A plugin that reads one page often reads the rest, so the
    // background pass starts too. Scans are left to it: their OCR is too slow to wait for.
    text->indexAll();
    auto promise = std::make_shared<std::promise<QString>>();
    std::future<QString> result = promise->get_future();
    JobHandle job = RenderService::instance()->post(m_session->ref(), RenderService::Visible,
                                                    [promise, page](pdf::View &view, const auto &) {
                                                        promise->set_value(
                                                            text::buildPageText(page, view.pageSize(page), view.words(page)).text);
                                                    });
    if (result.wait_for(kTextWait) == std::future_status::ready)
        return result.get();
    job.cancel();
    return {};
}

QString PluginManager::selectedText() const
{
    return m_view ? m_view->selectedText() : QString();
}

QVector<plugins::MarkedText> PluginManager::annotations() const
{
    if (!m_session)
        return {};
    QVector<plugins::MarkedText> marks;
    marks.reserve(m_session->annotations().size());
    for (const Annotation &annotation : m_session->annotations())
        marks.append({annotation, m_session->quote(annotation.id)});
    // Quotes of pages nobody has read yet arrive later, for the next call.
    if (!m_session->quotesResolved())
        m_session->resolveQuotes();
    return marks;
}

void PluginManager::goToPage(PageIndex page)
{
    if (!m_view)
        return;
    if (m_view == App::instance()->activeView())
        m_view->goToPage(page);
    else // From another page: bring the document to the front.
        App::instance()->showInDocument(m_session, page);
}

void PluginManager::notify(const QString &message)
{
    App::instance()->toast(message);
}

void PluginManager::setClipboard(const QString &text)
{
    App::instance()->copyText(text);
}

void PluginManager::showPanel(const QString &title, const QString &text)
{
    const plugins::PanelExcerpt shown = plugins::panelExcerpt(text);
    emit panelRequested(title, text, panelHtml(shown.text), shown.cut);
}

void PluginManager::saveText(const QString &suggestedName, const QString &text)
{
    if (m_saveFolder.isEmpty()) {
        emit saveRequested(suggestedName, text);
        return;
    }
    const QString path = QDir(m_saveFolder).filePath(QFileInfo(suggestedName).fileName());
    if (App::instance()->writeTextFile(path, text))
        App::instance()->toast(tr("Saved %1").arg(QFileInfo(path).fileName()), u"success"_s);
    else
        App::instance()->toast(tr("Could not save %1").arg(path), u"error"_s);
}

} // namespace lectern
