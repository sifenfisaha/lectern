// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/app.h"

#include "core/driver.h"
#include "core/pdf_view.h"
#include "core/thumbnails.h"
#include "recolor/recolor.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace lectern {

namespace {

struct PageKind {
    const char *kind;
    const char *title;
    const char *icon;
};
// The app's own pages. A page kind opens at most once.
constexpr PageKind kPages[] = {
    {"home", QT_TRANSLATE_NOOP("lectern::App", "Library"), "books"},
    {"stats", QT_TRANSLATE_NOOP("lectern::App", "Reading stats"), "chart-bar"},
    {"flashcards", QT_TRANSLATE_NOOP("lectern::App", "Flashcards"), "cards"},
    {"graph", QT_TRANSLATE_NOOP("lectern::App", "Graph"), "graph"},
    {"plugins", QT_TRANSLATE_NOOP("lectern::App", "Plugins"), "puzzle-piece"},
    {"settings", QT_TRANSLATE_NOOP("lectern::App", "Settings"), "gear-six"},
};

const PageKind *pageKind(const QString &kind)
{
    for (const PageKind &page : kPages) {
        if (kind == QLatin1String(page.kind))
            return &page;
    }
    return nullptr;
}

QByteArray encode(const QVariant &value)
{
    return QJsonDocument(QJsonArray{QJsonValue::fromVariant(value)}).toJson(QJsonDocument::Compact);
}

QVariant decode(const QByteArray &bytes)
{
    const QJsonArray array = QJsonDocument::fromJson(bytes).array();
    return array.isEmpty() ? QVariant() : array.first().toVariant();
}

QString canonical(const QString &path)
{
    const QFileInfo info(path);
    const QString resolved = info.canonicalFilePath();
    return resolved.isEmpty() ? info.absoluteFilePath() : resolved;
}

} // namespace

// ---- TabModel ----------------------------------------------------------------------------

int TabModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_tabs.size());
}

QString TabModel::titleOf(const Tab &tab) const
{
    if (tab.kind == QLatin1String("document"))
        return tab.session ? tab.session->title() : QString();
    if (tab.kind == QLatin1String("mindmap"))
        return tr("Mind map · %1").arg(tab.session ? tab.session->title() : QString());
    if (tab.kind == QLatin1String("compare"))
        return QStringLiteral("%1 ↔ %2").arg(tab.session ? tab.session->title() : QString(),
                                             tab.second ? tab.second->title() : QString());
    if (const PageKind *page = pageKind(tab.kind))
        return QCoreApplication::translate("lectern::App", page->title);
    return tab.kind;
}

QVariant TabModel::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_tabs.size())
        return {};
    const Tab &tab = m_tabs.at(index.row());
    switch (role) {
    case KeyRole: return tab.key;
    case KindRole: return tab.kind;
    case TitleRole: return titleOf(tab);
    case IconRole:
        if (tab.kind == QLatin1String("document"))
            return QStringLiteral("file-text");
        if (tab.kind == QLatin1String("mindmap"))
            return QStringLiteral("tree-structure");
        if (tab.kind == QLatin1String("compare"))
            return QStringLiteral("columns");
        if (const PageKind *page = pageKind(tab.kind))
            return QLatin1String(page->icon);
        return QStringLiteral("square");
    case SessionRole: return QVariant::fromValue(tab.session);
    case SecondRole: return QVariant::fromValue(tab.second);
    case ArgsRole: return tab.args;
    case PathRole: return tab.session ? tab.session->path() : QString();
    }
    return {};
}

QHash<int, QByteArray> TabModel::roleNames() const
{
    return {{KeyRole, "key"},         {KindRole, "kind"},     {TitleRole, "title"}, {IconRole, "iconName"},
            {SessionRole, "session"}, {SecondRole, "second"}, {ArgsRole, "args"},   {PathRole, "path"}};
}

int TabModel::append(const Tab &tab)
{
    beginInsertRows({}, int(m_tabs.size()), int(m_tabs.size()));
    m_tabs.append(tab);
    endInsertRows();
    emit countChanged();
    return int(m_tabs.size()) - 1;
}

TabModel::Tab TabModel::take(int index)
{
    beginRemoveRows({}, index, index);
    const Tab tab = m_tabs.takeAt(index);
    endRemoveRows();
    emit countChanged();
    return tab;
}

void TabModel::move(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_tabs.size() || to >= m_tabs.size())
        return;
    beginMoveRows({}, from, from, {}, to > from ? to + 1 : to);
    m_tabs.move(from, to);
    endMoveRows();
}

void TabModel::refresh(int index)
{
    emit dataChanged(this->index(index), this->index(index));
}

QVariantMap TabModel::get(int index) const
{
    QVariantMap map;
    if (index < 0 || index >= m_tabs.size())
        return map;
    const QModelIndex row = this->index(index);
    const auto names = roleNames();
    for (auto role = names.cbegin(); role != names.cend(); ++role)
        map.insert(QString::fromLatin1(role.value()), data(row, role.key()));
    return map;
}

// ---- App ---------------------------------------------------------------------------------

App::App(QObject *parent) : QObject(parent), m_tabs(this)
{
    const QString directory = dataDirectory();
    QDir().mkpath(directory);
    if (auto opened = store::Store::open(directory + QStringLiteral("/lectern.db"))) {
        m_store = std::move(*opened);
    } else {
        qWarning("The library could not be opened: %s", qPrintable(opened.error()));
        if (auto memory = store::Store::open(QStringLiteral(":memory:")))
            m_store = std::move(*memory);
    }

    DocumentSession::setAnnotationAuthor(setting(QStringLiteral("annotationAuthor")).toString());
    connect(this, &App::settingChanged, this, [this](const QString &key) {
        if (key == QLatin1String("annotationAuthor"))
            DocumentSession::setAnnotationAuthor(setting(key).toString());
    });
    m_theme = setting(QStringLiteral("theme"), QStringLiteral("dark")).toString();
    m_recolorPages = setting(QStringLiteral("recolorPages"), true).toBool();
    loadGlyphs();

    m_saveTabsTimer.setSingleShot(true);
    m_saveTabsTimer.setInterval(400);
    connect(&m_saveTabsTimer, &QTimer::timeout, this, &App::saveTabs);
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        saveTabs();
        // Sessions write their pending edits while the workers still run.
        for (const Shared &shared : std::as_const(m_sessions))
            shared.session->save();
    });
}

namespace {
App *theApp = nullptr;
}

App *App::instance()
{
    if (!theApp)
        theApp = new App(qApp);
    return theApp;
}

void App::shutdown()
{
    delete theApp;
    theApp = nullptr;
}

App *App::create(QQmlEngine *, QJSEngine *)
{
    App *app = instance();
    QQmlEngine::setObjectOwnership(app, QQmlEngine::CppOwnership);
    return app;
}

QString App::version() const
{
    return QCoreApplication::applicationVersion();
}

QString App::dataDirectory() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

void App::setCurrentTab(int index)
{
    index = std::clamp(index, -1, m_tabs.count() - 1);
    if (m_currentTab == index)
        return;
    m_currentTab = index;
    emit currentTabChanged();
    m_saveTabsTimer.start();
}

void App::setTheme(const QString &theme)
{
    if (m_theme == theme)
        return;
    m_theme = theme;
    setSetting(QStringLiteral("theme"), theme);
    emit themeChanged();
}

void App::setRecolorPages(bool recolor)
{
    if (m_recolorPages == recolor)
        return;
    m_recolorPages = recolor;
    setSetting(QStringLiteral("recolorPages"), recolor);
    emit themeChanged();
}

void App::setFocusMode(bool focus)
{
    if (m_focusMode == focus)
        return;
    m_focusMode = focus;
    emit focusModeChanged();
}

void App::setActiveView(PdfView *view)
{
    if (m_activeView == view)
        return;
    if (m_activeView)
        m_activeView->disconnect(this);
    m_activeView = view;
    if (view)
        connect(view, &QObject::destroyed, this, [this, view] {
            if (m_activeView == view)
                setActiveView(nullptr);
        });
    emit activeViewChanged();
}

DocumentSession *App::activeSession() const
{
    return m_activeView ? m_activeView->session() : nullptr;
}

qint64 App::docId(DocumentSession *session) const
{
    return m_docIds.value(session, 0);
}

// ---- Tabs --------------------------------------------------------------------------------

DocumentSession *App::acquire(const QString &path)
{
    Shared &shared = m_sessions[path];
    if (!shared.session) {
        shared.session = new DocumentSession(path, this);
        QQmlEngine::setObjectOwnership(shared.session, QQmlEngine::CppOwnership);
        DocumentSession *session = shared.session;
        connect(session, &DocumentSession::statusChanged, this, [this, session] {
            for (int i = 0; i < m_tabs.count(); ++i) {
                const TabModel::Tab &tab = m_tabs.tabs().at(i);
                if (tab.session == session || tab.second == session)
                    m_tabs.refresh(i);
            }
            if (session->status() == DocumentSession::Status::Ready && !m_docIds.contains(session))
                registerDocument(session);
        });
        connect(session, &DocumentSession::saveFailed, this, [this, session](const QString &message) {
            toast(tr("Could not save %1: %2").arg(session->fileName(), message), QStringLiteral("error"));
        });
    }
    ++shared.users;
    return shared.session;
}

void App::release(DocumentSession *session)
{
    if (!session)
        return;
    const auto shared = m_sessions.find(session->path());
    if (shared == m_sessions.end() || --shared->users > 0)
        return;
    m_sessions.erase(shared);
    emit documentClosed(session);
    m_docIds.remove(session);
    m_pendingPage.remove(session);
    session->save();
    session->deleteLater();
}

void App::registerDocument(DocumentSession *session)
{
    if (m_store) {
        store::DocRecord record;
        record.path = session->path();
        record.fingerprint = session->fingerprint();
        record.title = session->title();
        record.author = session->info().author;
        record.pageCount = session->pageCount();
        m_docIds.insert(session, m_store->touchDocument(record, QDateTime::currentDateTime()));
    }
    emit libraryChanged();
    emit documentOpened(session);
    if (const auto page = m_pendingPage.constFind(session); page != m_pendingPage.cend()) {
        const int target = *page;
        m_pendingPage.erase(page);
        // After the tab has put the reader back where they left off.
        QTimer::singleShot(0, this, [this, session, target] { emit showRequested(session, target, 0.0); });
    }
}

int App::addTab(const TabModel::Tab &tab)
{
    TabModel::Tab added = tab;
    added.key = m_nextKey++;
    const int index = m_tabs.append(added);
    setCurrentTab(index);
    m_saveTabsTimer.start();
    return index;
}

void App::openFile(const QString &pathOrUrl, int page)
{
    const QString local = localPath(pathOrUrl);
    if (!QFileInfo(local).isFile()) {
        toast(tr("%1 was not found.").arg(fileName(local)), QStringLiteral("error"));
        return;
    }
    const QString path = canonical(local);
    for (int i = 0; i < m_tabs.count(); ++i) {
        const TabModel::Tab &tab = m_tabs.tabs().at(i);
        if (tab.kind == QLatin1String("document") && tab.session->path() == path) {
            setCurrentTab(i);
            if (page >= 0)
                emit showRequested(tab.session, page, 0.0);
            return;
        }
    }
    DocumentSession *session = acquire(path);
    if (page >= 0) {
        if (session->status() == DocumentSession::Status::Ready)
            QTimer::singleShot(0, this, [this, session, page] { emit showRequested(session, page, 0.0); });
        else
            m_pendingPage.insert(session, page);
    }
    addTab({0, QStringLiteral("document"), session, nullptr, {}});
}

void App::openPage(const QString &kind)
{
    if (!pageKind(kind))
        return;
    for (int i = 0; i < m_tabs.count(); ++i) {
        if (m_tabs.tabs().at(i).kind == kind) {
            setCurrentTab(i);
            return;
        }
    }
    addTab({0, kind, nullptr, nullptr, {}});
}

void App::openMindMap(DocumentSession *session)
{
    if (!session)
        return;
    for (int i = 0; i < m_tabs.count(); ++i) {
        const TabModel::Tab &tab = m_tabs.tabs().at(i);
        if (tab.kind == QLatin1String("mindmap") && tab.session == session) {
            setCurrentTab(i);
            return;
        }
    }
    addTab({0, QStringLiteral("mindmap"), acquire(session->path()), nullptr, {}});
}

void App::openCompare(const QString &leftPath, const QString &rightPath)
{
    const QString left = localPath(leftPath);
    const QString right = localPath(rightPath);
    if (!QFileInfo(left).isFile() || !QFileInfo(right).isFile()) {
        toast(tr("Both files must exist to compare them."), QStringLiteral("error"));
        return;
    }
    addTab({0, QStringLiteral("compare"), acquire(canonical(left)), acquire(canonical(right)), {}});
}

void App::closeTab(int index)
{
    if (index < 0 || index >= m_tabs.count())
        return;
    const int current = m_currentTab;
    const TabModel::Tab tab = m_tabs.take(index);
    release(tab.session);
    release(tab.second);

    if (m_tabs.count() == 0) {
        m_currentTab = -1;
        openPage(QStringLiteral("home"));
        return;
    }
    // The tab to the right slides into a closed current tab's place.
    const int next = index < current ? current - 1 : std::min(current, m_tabs.count() - 1);
    m_currentTab = -1;
    setCurrentTab(next);
    m_saveTabsTimer.start();
}

void App::moveTab(int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= m_tabs.count() || to >= m_tabs.count())
        return;
    const int key = m_tabs.tabs().at(m_currentTab).key;
    m_tabs.move(from, to);
    for (int i = 0; i < m_tabs.count(); ++i) {
        if (m_tabs.tabs().at(i).key == key && i != m_currentTab) {
            m_currentTab = i;
            emit currentTabChanged();
        }
    }
    m_saveTabsTimer.start();
}

void App::showInDocument(DocumentSession *session, int page, double top)
{
    if (!session)
        return;
    for (int i = 0; i < m_tabs.count(); ++i) {
        const TabModel::Tab &tab = m_tabs.tabs().at(i);
        if (tab.kind == QLatin1String("document") && tab.session == session) {
            setCurrentTab(i);
            emit showRequested(session, page, top);
            return;
        }
    }
    openFile(session->path(), page);
}

void App::openFileAt(const QString &pathOrUrl, const QString &panel)
{
    openFile(pathOrUrl);
    DocumentSession *session = sessionFor(canonical(localPath(pathOrUrl)));
    if (!session)
        return;
    // A page that is already up takes the request from the signal. A page still being made
    // takes it when it appears.
    m_panelRequests.insert(session, panel);
    emit panelRequested(session, panel);
}

QString App::takePanelRequest(DocumentSession *session)
{
    return m_panelRequests.take(session);
}

void App::saveTabs()
{
    if (!m_store || !m_started)
        return;
    QJsonArray tabs;
    for (const TabModel::Tab &tab : m_tabs.tabs()) {
        QJsonObject entry{{QStringLiteral("kind"), tab.kind}};
        if (tab.session)
            entry.insert(QStringLiteral("path"), tab.session->path());
        if (tab.second)
            entry.insert(QStringLiteral("second"), tab.second->path());
        tabs.append(entry);
    }
    const QJsonObject state{{QStringLiteral("tabs"), tabs}, {QStringLiteral("current"), m_currentTab}};
    m_store->setValue(QStringLiteral("session/tabs"), QJsonDocument(state).toJson(QJsonDocument::Compact));
}

void App::start()
{
    if (m_started)
        return;
    int current = -1;
    if (m_store && setting(QStringLiteral("restoreTabs"), true).toBool()) {
        const QJsonObject state = QJsonDocument::fromJson(m_store->value(QStringLiteral("session/tabs"))).object();
        for (const QJsonValue &value : state.value(QStringLiteral("tabs")).toArray()) {
            const QJsonObject entry = value.toObject();
            const QString kind = entry.value(QStringLiteral("kind")).toString();
            const QString path = entry.value(QStringLiteral("path")).toString();
            const QString second = entry.value(QStringLiteral("second")).toString();
            // A file that has gone since the last run is skipped without a message.
            if (kind == QLatin1String("document") && QFileInfo(path).isFile())
                openFile(path);
            else if (kind == QLatin1String("compare") && QFileInfo(path).isFile() && QFileInfo(second).isFile())
                openCompare(path, second);
            else if (kind == QLatin1String("mindmap") && QFileInfo(path).isFile())
                addTab({0, kind, acquire(canonical(path)), nullptr, {}});
            else
                openPage(kind);
        }
        current = state.value(QStringLiteral("current")).toInt(-1);
    }
    if (current >= 0 && current < m_tabs.count())
        setCurrentTab(current);
    for (const QString &file : std::as_const(m_startupFiles))
        openFile(file);
    if (m_tabs.count() == 0)
        openPage(QStringLiteral("home"));
    m_started = true;
    saveTabs();
}

// ---- Saved state -------------------------------------------------------------------------

QVariantMap App::viewState(DocumentSession *session) const
{
    const qint64 doc = docId(session);
    if (!m_store || !doc)
        return {};
    return QJsonDocument::fromJson(m_store->documentValue(doc, QStringLiteral("view"))).object().toVariantMap();
}

void App::saveViewState(DocumentSession *session, const QVariantMap &state)
{
    const qint64 doc = docId(session);
    if (!m_store || !doc)
        return;
    m_store->setDocumentValue(doc, QStringLiteral("view"),
                              QJsonDocument(QJsonObject::fromVariantMap(state)).toJson(QJsonDocument::Compact));
}

QVariant App::setting(const QString &key, const QVariant &fallback) const
{
    if (!m_store)
        return fallback;
    const QByteArray stored = m_store->value(QStringLiteral("settings/") + key);
    return stored.isEmpty() ? fallback : decode(stored);
}

void App::setSetting(const QString &key, const QVariant &value)
{
    if (!m_store || setting(key) == value)
        return;
    m_store->setValue(QStringLiteral("settings/") + key, encode(value));
    emit settingChanged(key);
}

QVariantList App::library() const
{
    QVariantList list;
    if (!m_store)
        return list;
    for (const store::DocRecord &record : m_store->documents()) {
        const QJsonObject view = QJsonDocument::fromJson(m_store->documentValue(record.id, QStringLiteral("view"))).object();
        const int page = view.value(QStringLiteral("current")).toInt(view.value(QStringLiteral("page")).toInt());
        list.append(QVariantMap{
            {QStringLiteral("id"), record.id},
            {QStringLiteral("path"), record.path},
            {QStringLiteral("title"), record.title.isEmpty() ? QFileInfo(record.path).completeBaseName() : record.title},
            {QStringLiteral("author"), record.author},
            {QStringLiteral("pageCount"), record.pageCount},
            {QStringLiteral("page"), page},
            {QStringLiteral("progress"), record.pageCount > 0 ? double(page + 1) / record.pageCount : 0.0},
            {QStringLiteral("lastOpened"), record.lastOpened},
            {QStringLiteral("seconds"), m_store->totals(record.id).seconds},
            {QStringLiteral("exists"), QFileInfo::exists(record.path)},
        });
    }
    return list;
}

void App::removeFromLibrary(qint64 docId)
{
    if (!m_store)
        return;
    m_store->removeDocument(docId);
    emit libraryChanged();
}

// ---- Small services ----------------------------------------------------------------------

QVariantMap App::pageTheme(const QString &name) const
{
    const recolor::PageTheme theme = name == QLatin1String("dark")       ? recolor::darkTheme()
                                     : name == QLatin1String("sepia")    ? recolor::sepiaTheme()
                                     : name == QLatin1String("contrast") ? recolor::highContrastTheme()
                                                                         : recolor::lightTheme();
    return {{QStringLiteral("paper"), theme.paper},       {QStringLiteral("ink"), theme.ink},
            {QStringLiteral("amount"), theme.amount},     {QStringLiteral("chroma"), theme.chroma},
            {QStringLiteral("contrast"), theme.contrast}, {QStringLiteral("pictureDim"), theme.pictureDim}};
}

QUrl App::featureUrl(const QString &file) const
{
    const QString resource = QStringLiteral(":/qt/qml/Lectern/") + file;
    return QFile::exists(resource) ? QUrl(QStringLiteral("qrc") + resource) : QUrl();
}

QVariantList App::extraCommands() const
{
    QVariantList all;
    for (const QVariantList &commands : m_extraCommands)
        all += commands;
    return all;
}

void App::setBadge(const QString &kind, int count)
{
    if (m_badges.value(kind).toInt() == count)
        return;
    if (count > 0)
        m_badges.insert(kind, count);
    else
        m_badges.remove(kind);
    emit badgesChanged();
}

void App::setExtraCommands(const QString &source, const QVariantList &commands)
{
    if (commands.isEmpty())
        m_extraCommands.remove(source);
    else
        m_extraCommands.insert(source, commands);
    emit extraCommandsChanged();
}

void App::runExtraCommand(const QString &id)
{
    emit extraCommandInvoked(id);
}

void App::documentCommand(const QString &name)
{
    emit documentCommandRequested(name);
}

void App::noteReadingRecorded()
{
    emit readingRecorded();
}

void App::requestFlashcard(DocumentSession *session, int page, const QString &quote)
{
    emit flashcardRequested(session, page, quote);
}

QString App::thumbnail(const QString &path, int page) const
{
    return ThumbnailProvider::url(path, page);
}

namespace {

bool opensInBrowser(const QUrl &url)
{
    static const QStringList allowed{QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("mailto")};
    return allowed.contains(url.scheme().toLower());
}

} // namespace

QString App::addressToOpen(const QUrl &url) const
{
    return opensInBrowser(url) ? QString::fromLatin1(url.toEncoded()) : QString();
}

void App::openUrl(const QUrl &url)
{
    if (!opensInBrowser(url)) {
        toast(tr("Lectern does not open “%1” links.").arg(url.scheme()), QStringLiteral("error"));
        return;
    }
    // A scripted run must not reach out of its sandbox, so it only reports the link.
    if (Driver::instance()->isActive() || QDesktopServices::openUrl(url))
        toast(tr("Opened %1").arg(url.toDisplayString(QUrl::RemoveQuery | QUrl::RemoveFragment)));
    else
        toast(tr("No browser could be opened for %1").arg(url.toDisplayString()), QStringLiteral("error"));
}

QString App::clipboardText() const
{
    return QGuiApplication::clipboard()->text();
}

bool App::writeTextFile(const QString &pathOrUrl, const QString &text)
{
    const QString path = localPath(pathOrUrl);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(text.toUtf8());
    return file.commit();
}

void App::openExternally(const QString &pathOrUrl)
{
    const QUrl url = pathOrUrl.contains(QLatin1String("://")) ? QUrl(pathOrUrl) : QUrl::fromLocalFile(pathOrUrl);
    if (Driver::instance()->isActive()) {
        toast(tr("Opened %1").arg(url.fileName()));
        return;
    }
    if (!QDesktopServices::openUrl(url))
        toast(tr("Nothing on this computer opens %1.").arg(url.fileName()), QStringLiteral("error"));
}

void App::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

void App::toast(const QString &message, const QString &kind)
{
    // A notice quotes file names, addresses and plugins, and nobody reads a long one in time.
    emit toastRequested(clipped(message, kLabelChars), kind);
}

void App::loadGlyphs()
{
    QFile css(QStringLiteral(":/fonts/phosphor/regular.css"));
    if (!css.open(QIODevice::ReadOnly))
        return;
    static const QRegularExpression rule(QStringLiteral(R"(\.ph-([a-z0-9-]+):before\s*\{\s*content:\s*"\\([0-9a-f]+)\")"));
    auto match = rule.globalMatch(QString::fromUtf8(css.readAll()));
    while (match.hasNext()) {
        const auto found = match.next();
        m_glyphs.insert(found.captured(1), QString(QChar(found.captured(2).toUInt(nullptr, 16))));
    }
}

QString App::glyph(const QString &icon) const
{
    return m_glyphs.value(icon);
}

QString App::localPath(const QString &pathOrUrl) const
{
    if (pathOrUrl.startsWith(QLatin1String("file:")))
        return QUrl(pathOrUrl).toLocalFile();
    return pathOrUrl;
}

QString App::fileName(const QString &path) const
{
    return QFileInfo(path).fileName();
}

QString App::formatDuration(qint64 seconds) const
{
    if (seconds < 60)
        return tr("%1 s").arg(seconds);
    const qint64 minutes = seconds / 60;
    if (minutes < 60)
        return tr("%1 min").arg(minutes);
    return minutes % 60 ? tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60) : tr("%1 h").arg(minutes / 60);
}

QString App::formatWhen(const QDateTime &when) const
{
    if (!when.isValid())
        return {};
    const qint64 days = when.date().daysTo(QDate::currentDate());
    if (days <= 0)
        return tr("Today");
    if (days == 1)
        return tr("Yesterday");
    if (days < 7)
        return tr("%1 days ago").arg(days);
    return QLocale().toString(when.date(), QLocale::ShortFormat);
}

} // namespace lectern
