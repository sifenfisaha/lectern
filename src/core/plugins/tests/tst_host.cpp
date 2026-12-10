// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugins/host.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <lua.hpp>

#include <chrono>
#include <clocale>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <thread>

using namespace lectern;
using namespace lectern::plugins;
using namespace Qt::StringLiterals;

namespace {

/// Records every call a script makes and answers from public fields.
class FakeApi : public HostApi {
public:
    QString path = u"/home/reader/papers/attention.pdf"_s;
    QString title = u"Attention"_s;
    QStringList pages;
    PageIndex current = -1;
    QString selection;
    QVector<MarkedText> marks;
    std::function<void(PageIndex)> onGoToPage;

    mutable QList<PageIndex> textRequests;
    QList<PageIndex> jumps;
    QStringList notifications;
    QStringList clipboard;
    QList<QStringList> panels; // {title, text}
    QList<QStringList> saved;  // {suggested name, text}

    QString documentPath() const override { return path; }
    QString documentTitle() const override { return title; }
    int pageCount() const override { return int(pages.size()); }
    PageIndex currentPage() const override { return current; }
    QString pageText(PageIndex page) const override
    {
        textRequests.append(page);
        return pages.value(page);
    }
    QString selectedText() const override { return selection; }
    QVector<MarkedText> annotations() const override { return marks; }

    void goToPage(PageIndex page) override
    {
        jumps.append(page);
        current = page;
        if (onGoToPage)
            onGoToPage(page);
    }
    void notify(const QString &message) override { notifications.append(message); }
    void setClipboard(const QString &text) override { clipboard.append(text); }
    void showPanel(const QString &panelTitle, const QString &text) override { panels.append({panelTitle, text}); }
    void saveText(const QString &suggestedName, const QString &text) override { saved.append({suggestedName, text}); }
};

void writeFile(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        qFatal("cannot write %s", qPrintable(path));
}

void writePlugin(const QTemporaryDir &root, const QString &id, const QByteArray &source)
{
    writeFile(root.filePath(id + u"/plugin.lua"_s), source);
}

/// A plugin whose one command, "<id>.run", runs `body`.
QByteArray commandPlugin(const QByteArray &body)
{
    return "return { commands = { { id = 'run', title = 'Run', run = function()\n" + body + "\nend } } }\n";
}

/// A healthy neighbour: "good.ping" notifies "pong".
void writeGoodPlugin(const QTemporaryDir &root)
{
    writePlugin(root, u"good"_s, "return { commands = { { id = 'ping', run = function() lectern.notify('pong') end } } }");
}

PluginInfo pluginInfo(const Host &host, const QString &id)
{
    for (const PluginInfo &info : host.plugins()) {
        if (info.id == id)
            return info;
    }
    qFatal("no plugin %s", qPrintable(id));
}

QStringList pluginIds(const Host &host)
{
    QStringList ids;
    for (const PluginInfo &info : host.plugins())
        ids.append(info.id);
    return ids;
}

QStringList commandIds(const Host &host)
{
    QStringList ids;
    for (const Command &command : host.commands())
        ids.append(command.id);
    return ids;
}

QStringList messagesFor(const QSignalSpy &logged, const QString &pluginId)
{
    QStringList messages;
    for (const QList<QVariant> &arguments : logged) {
        if (arguments.at(0).toString() == pluginId)
            messages.append(arguments.at(1).toString());
    }
    return messages;
}

/// Pages whose text says which page they are, counted from 1 like a reader would.
QStringList numberedPages(int count)
{
    QStringList pages;
    for (int i = 1; i <= count; ++i)
        pages.append(u"text of page %1"_s.arg(i));
    return pages;
}

QString words(int count)
{
    return QStringList(count, u"word"_s).join(u' ') + u'\n';
}

MarkedText mark(AnnotationKind kind, PageIndex page, const QString &quote, const QString &text = {},
                const QColor &color = {})
{
    MarkedText marked;
    marked.annotation.kind = kind;
    marked.annotation.page = page;
    marked.annotation.text = text;
    marked.annotation.color = color;
    marked.quote = quote;
    return marked;
}

/// What the command "run" of the plugin `source`, loaded as "diff", notifies in a stock Lua state,
/// run again and again until it notifies "done". The state runs in the C locale, as the stock
/// `lua` program does: QCoreApplication has switched this process to the reader's locale.
QStringList stockNotifications(const QByteArray &source)
{
    const QByteArray collate = std::setlocale(LC_COLLATE, nullptr);
    const QByteArray numeric = std::setlocale(LC_NUMERIC, nullptr);
    std::setlocale(LC_COLLATE, "C");
    std::setlocale(LC_NUMERIC, "C");
    const auto restore = qScopeGuard([&] {
        std::setlocale(LC_COLLATE, collate.constData());
        std::setlocale(LC_NUMERIC, numeric.constData());
    });

    static const char driver[] = R"(
local source = ...
local notes = {}
lectern = { notify = function(text) notes[rawlen(notes) + 1] = text end }
local plugin = assert(load(source, "@diff/plugin.lua", "t"))()
for _ = 1, 100 do
  plugin.commands[1].run()
  if notes[rawlen(notes)] == "done" then break end
end
return notes
)";
    lua_State *L = luaL_newstate();
    luaL_openlibs(L);
    QStringList notes;
    int status = luaL_loadstring(L, driver);
    if (status == LUA_OK) {
        lua_pushlstring(L, source.constData(), std::size_t(source.size()));
        status = lua_pcall(L, 1, 1, 0);
    }
    if (status != LUA_OK) {
        notes.append(u"stock Lua failed: "_s + QString::fromUtf8(lua_tostring(L, -1)));
    } else {
        for (lua_Integer i = 1; lua_rawgeti(L, -1, i) == LUA_TSTRING; ++i) {
            notes.append(QString::fromUtf8(lua_tostring(L, -1)));
            lua_pop(L, 1);
        }
    }
    lua_close(L);
    return notes;
}

/// Sets `category` to the first of `names` that this machine has, or failing that, that the build
/// compiled for the tests. Returns the name, or null when there is none.
const char *chooseLocale(int category, std::initializer_list<const char *> names)
{
    const auto first = [&]() -> const char * {
        for (const char *name : names) {
            if (std::setlocale(category, name))
                return name;
        }
        return nullptr;
    };
    if (const char *name = first())
        return name;
#ifdef LECTERN_TEST_LOCALES
    qputenv("LOCPATH", LECTERN_TEST_LOCALES);
    const auto unset = qScopeGuard([] { qunsetenv("LOCPATH"); });
    return first();
#else
    return nullptr;
#endif
}

/// A loop with no call in it, whose every pass copies and hashes 12 MiB. Only the timer ends it
/// in time: with the instruction count alone it ran for 5.3 s.
const QByteArray kSlowInstructions =
    "local s, t, i = string.rep('x', 12 << 20), {}, 0 while true do i = i + 1 t[s .. i] = nil end";

} // namespace

// The Lua sources below avoid '#' inside raw strings: moc reads it as a directive and then finds
// no class to process. rawlen() stands in for the length operator.
class TestHost : public QObject {
    Q_OBJECT

private slots:
    void loadFindsPluginsAndTheirCommands()
    {
        QTemporaryDir root;
        writePlugin(root, u"alpha"_s, R"(
return {
  name = "Alpha", version = "2.1", description = "The first plugin", author = "Ada",
  commands = {
    { id = "first", title = "First thing", shortcut = "Ctrl+Alt+1", run = function() end },
    { id = "second", run = function() end },
  },
})");
        writePlugin(root, u"beta"_s, R"(return { commands = { { id = "go", title = "Go", run = function() end } } })");
        writeFile(root.filePath(u"notes/readme.txt"_s), "a folder without plugin.lua");
        writeFile(root.filePath(u"loose.lua"_s), "return {}");

        FakeApi api;
        Host host(&api);
        QSignalSpy pluginsChanged(&host, &Host::pluginsChanged);
        QSignalSpy commandsChanged(&host, &Host::commandsChanged);
        host.load({root.path()});

        const QVector<PluginInfo> plugins = host.plugins();
        QCOMPARE(pluginIds(host), QStringList({u"alpha"_s, u"beta"_s}));
        QCOMPARE(plugins[0].name, u"Alpha"_s);
        QCOMPARE(plugins[0].version, u"2.1"_s);
        QCOMPARE(plugins[0].description, u"The first plugin"_s);
        QCOMPARE(plugins[0].author, u"Ada"_s);
        QCOMPARE(plugins[0].directory, root.filePath(u"alpha"_s));
        QVERIFY(plugins[0].enabled);
        QCOMPARE(plugins[0].error, QString());
        QCOMPARE(plugins[1].name, u"beta"_s); // The folder name when the table has none.
        QCOMPARE(plugins[1].version, QString());
        QCOMPARE(plugins[1].error, QString());

        const QVector<Command> commands = host.commands();
        QCOMPARE(commands.size(), 3);
        QCOMPARE(commands[0].id, u"alpha.first"_s);
        QCOMPARE(commands[0].pluginId, u"alpha"_s);
        QCOMPARE(commands[0].title, u"First thing"_s);
        QCOMPARE(commands[0].shortcut, u"Ctrl+Alt+1"_s);
        QCOMPARE(commands[1].id, u"alpha.second"_s);
        QCOMPARE(commands[1].title, u"second"_s); // The command id when it has no title.
        QCOMPARE(commands[1].shortcut, QString());
        QCOMPARE(commands[2].id, u"beta.go"_s);
        QCOMPARE(commands[2].pluginId, u"beta"_s);
        QCOMPARE(commands[2].title, u"Go"_s);

        QVERIFY(pluginsChanged.count() >= 1);
        QVERIFY(commandsChanged.count() >= 1);
    }

    void loadReplacesWhatWasLoaded()
    {
        QTemporaryDir first;
        QTemporaryDir second;
        writePlugin(first, u"shared"_s, commandPlugin("lectern.notify('from first')"));
        writePlugin(first, u"only-first"_s, commandPlugin(""));
        writePlugin(second, u"shared"_s, commandPlugin("lectern.notify('from second')"));
        writePlugin(second, u"only-second"_s, commandPlugin(""));

        FakeApi api;
        Host host(&api);
        host.load({first.path(), second.path()});
        // An earlier directory wins when two hold a plugin of the same name.
        QCOMPARE(pluginIds(host), QStringList({u"only-first"_s, u"shared"_s, u"only-second"_s}));
        QCOMPARE(pluginInfo(host, u"shared"_s).directory, first.filePath(u"shared"_s));
        host.run(u"shared.run"_s);
        QCOMPARE(api.notifications, QStringList({u"from first"_s}));

        host.load({second.path()});
        QCOMPARE(pluginIds(host), QStringList({u"only-second"_s, u"shared"_s}));
        host.run(u"shared.run"_s);
        QCOMPARE(api.notifications, QStringList({u"from first"_s, u"from second"_s}));

        host.load({});
        QVERIFY(host.plugins().isEmpty());
        QVERIFY(host.commands().isEmpty());
    }

    void scriptCallsReachTheHostApi()
    {
        QTemporaryDir root;
        writePlugin(root, u"probe"_s, commandPlugin(R"(
          lectern.notify(lectern.document_path())
          lectern.notify(lectern.document_title())
          lectern.notify(tostring(lectern.page_count()))
          lectern.notify(tostring(lectern.current_page()))
          lectern.notify(lectern.page_text(3))
          lectern.notify(lectern.selection())
          lectern.go_to_page(7)
          lectern.set_clipboard("copied text")
          lectern.show_panel("Summary", "**bold**")
          lectern.save_text("notes.md", "*Notes*")
        )"));
        FakeApi api;
        api.pages = numberedPages(10);
        api.current = 4;
        api.selection = u"selected words"_s;
        Host host(&api);
        host.load({root.path()});
        host.run(u"probe.run"_s);

        QCOMPARE(pluginInfo(host, u"probe"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({api.path, api.title, u"10"_s, u"5"_s, u"text of page 3"_s,
                                                 u"selected words"_s}));
        QCOMPARE(api.textRequests, QList<PageIndex>({2}));
        QCOMPARE(api.jumps, QList<PageIndex>({6}));
        QCOMPARE(api.clipboard, QStringList({u"copied text"_s}));
        QCOMPARE(api.panels, QList<QStringList>({{u"Summary"_s, u"**bold**"_s}}));
        QCOMPARE(api.saved, QList<QStringList>({{u"notes.md"_s, u"*Notes*"_s}}));
    }

    void annotationsReachLuaAsTables()
    {
        QTemporaryDir root;
        writePlugin(root, u"marks"_s, commandPlugin(R"(
          for _, a in ipairs(lectern.annotations()) do
            lectern.notify(table.concat({ a.kind, tostring(a.page), a.text, a.quote, tostring(a.color) }, "|"))
          end
        )"));
        FakeApi api;
        api.pages = numberedPages(10);
        api.marks = {
            mark(AnnotationKind::Highlight, 0, u"a quote"_s, u"a comment"_s, QColor(255, 204, 0)),
            mark(AnnotationKind::Underline, 1, u"under"_s, {}, QColor(0, 128, 255)),
            mark(AnnotationKind::Strikeout, 2, u"struck"_s, {}, QColor(255, 0, 0)),
            mark(AnnotationKind::Squiggly, 3, u"wavy"_s, {}, QColor(0, 255, 0)),
            mark(AnnotationKind::Ink, 4, {}, u"drawn"_s, QColor(0, 0, 0)),
            mark(AnnotationKind::Note, 9, {}, u"note body"_s),
        };
        Host host(&api);
        host.load({root.path()});
        host.run(u"marks.run"_s);

        QCOMPARE(api.notifications, QStringList({
                                        u"highlight|1|a comment|a quote|#ffcc00"_s,
                                        u"underline|2||under|#0080ff"_s,
                                        u"strikeout|3||struck|#ff0000"_s,
                                        u"squiggly|4||wavy|#00ff00"_s,
                                        u"ink|5|drawn||#000000"_s,
                                        u"note|10|note body||nil"_s,
                                    }));
    }

    void absentThingsReadAsNil()
    {
        QTemporaryDir root;
        writePlugin(root, u"probe"_s, commandPlugin(R"(
          lectern.notify(table.concat({ tostring(lectern.document_path()), tostring(lectern.document_title()),
            tostring(lectern.page_count()), tostring(lectern.current_page()), tostring(lectern.selection()),
            tostring(rawlen(lectern.annotations())) }, "|"))
        )"));
        FakeApi api;
        api.path.clear();
        api.title.clear();
        Host host(&api);
        host.load({root.path()});
        host.run(u"probe.run"_s);
        QCOMPARE(api.notifications, QStringList({u"nil|nil|0|nil|nil|0"_s}));
    }

    void pageNumbersAreChecked_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QString>("error");
        QTest::newRow("page_text(0)") << QByteArray("lectern.page_text(0)") << u"page 0 is not between 1 and 3"_s;
        QTest::newRow("page_text(4)") << QByteArray("lectern.page_text(4)") << u"page 4 is not between 1 and 3"_s;
        QTest::newRow("go_to_page(0)") << QByteArray("lectern.go_to_page(0)") << u"page 0 is not between 1 and 3"_s;
        QTest::newRow("go_to_page(4)") << QByteArray("lectern.go_to_page(4)") << u"page 4 is not between 1 and 3"_s;
        QTest::newRow("go_to_page('x')") << QByteArray("lectern.go_to_page('x')") << u"number expected"_s;
    }

    void pageNumbersAreChecked()
    {
        QFETCH(QByteArray, body);
        QFETCH(QString, error);
        QTemporaryDir root;
        writePlugin(root, u"probe"_s, commandPlugin(body));
        FakeApi api;
        api.pages = numberedPages(3);
        Host host(&api);
        host.load({root.path()});
        host.run(u"probe.run"_s);

        const QString message = pluginInfo(host, u"probe"_s).error;
        QVERIFY2(message.contains(error), qPrintable(message));
        QVERIFY(api.textRequests.isEmpty());
        QVERIFY(api.jumps.isEmpty());
    }

    void eventsReachTheirHandlers()
    {
        QTemporaryDir root;
        writePlugin(root, u"listener"_s, R"(
return {
  on = {
    page_changed = function(event)
      lectern.notify(table.concat({ tostring(event.page), event.reason, tostring(event.smooth), tostring(event.zoom),
        tostring(event.count), tostring(rawlen(event.words)), event.words[2], tostring(event.annotation.page) }, "|"))
    end,
    selection_changed = function(event) lectern.notify("empty payload: " .. tostring(next(event) == nil)) end,
  },
})");
        writePlugin(root, u"bystander"_s, R"(
return {
  commands = { { id = "ping", run = function() lectern.notify("bystander ok") end } },
  on = { document_opened = function() lectern.notify("bystander opened") end },
})");
        FakeApi api;
        api.pages = numberedPages(10);
        Host host(&api);
        QSignalSpy logged(&host, &Host::logged);
        host.load({root.path()});

        host.emitEvent(u"page_changed"_s, {
                                              {u"page"_s, 2},
                                              {u"reason"_s, u"scroll"_s},
                                              {u"smooth"_s, true},
                                              {u"zoom"_s, 1.5},
                                              {u"count"_s, 7.0},
                                              {u"words"_s, QStringList({u"a"_s, u"b"_s, u"c"_s})},
                                              {u"annotation"_s, QVariantMap({{u"page"_s, 6}})},
                                          });
        host.emitEvent(u"selection_changed"_s);
        host.emitEvent(u"document_closed"_s); // Nobody handles it.

        QCOMPARE(api.notifications, QStringList({u"3|scroll|true|1.5|7|3|b|7"_s, u"empty payload: true"_s}));
        host.run(u"bystander.ping"_s);
        QCOMPARE(api.notifications.last(), u"bystander ok"_s);
        QVERIFY(logged.isEmpty());
        QCOMPARE(pluginInfo(host, u"listener"_s).error, QString());
        QCOMPARE(pluginInfo(host, u"bystander"_s).error, QString());
    }

    void callsDuringAScriptWaitForIt()
    {
        QTemporaryDir root;
        writePlugin(root, u"jumper"_s, R"(
return {
  commands = { { id = "jump", run = function() lectern.go_to_page(3); lectern.notify("jumped") end } },
  on = { page_changed = function(event) lectern.notify("now on " .. event.page) end },
})");
        writePlugin(root, u"fragile"_s, R"(return { on = { page_changed = function() error("fragile handler") end } })");
        FakeApi api;
        api.pages = numberedPages(10);
        Host host(&api);
        // The app tells plugins about the page change while go_to_page is still running.
        api.onGoToPage = [&host](PageIndex page) { host.emitEvent(u"page_changed"_s, {{u"page"_s, page}}); };
        host.load({root.path()});

        host.run(u"jumper.jump"_s);
        QCOMPARE(api.notifications, QStringList({u"jumped"_s, u"now on 3"_s}));
        QVERIFY(pluginInfo(host, u"fragile"_s).error.contains(u"fragile handler"_s));
        QCOMPARE(pluginInfo(host, u"jumper"_s).error, QString());

        host.run(u"jumper.jump"_s);
        QCOMPARE(api.notifications.size(), 4);
    }

    void sandboxBlocksEscapes_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::newRow("io.open") << QByteArray("local f = io.open([[MARKER]], 'w') f:write('x') f:close()");
        QTest::newRow("os.execute") << QByteArray("os.execute('touch ' .. [[MARKER]])");
        QTest::newRow("os.remove") << QByteArray("os.remove([[VICTIM]])");
        QTest::newRow("require") << QByteArray("require('io').open([[MARKER]], 'w'):close()");
        QTest::newRow("dofile") << QByteArray("dofile([[ESCAPE]])");
        QTest::newRow("loadfile") << QByteArray("loadfile([[ESCAPE]])()");
        QTest::newRow("load") << QByteArray("load(\"lectern.notify('escaped')\")()");
        QTest::newRow("debug") << QByteArray("debug.sethook()");
        QTest::newRow("package") << QByteArray("package.loadlib('libc.so.6', 'system')('touch ' .. [[MARKER]])");
        QTest::newRow("__gc") << QByteArray("setmetatable({}, { __gc = function() lectern.notify('escaped') end })");
    }

    void sandboxBlocksEscapes()
    {
        QFETCH(QByteArray, body);
        QTemporaryDir root;
        QTemporaryDir outside;
        const QString marker = outside.filePath(u"marker"_s);
        const QString victim = outside.filePath(u"victim"_s);
        const QString escape = outside.filePath(u"escape.lua"_s);
        writeFile(victim, "keep me");
        writeFile(escape, "lectern.notify('escaped')");
        body.replace("MARKER", marker.toUtf8()).replace("VICTIM", victim.toUtf8()).replace("ESCAPE", escape.toUtf8());
        writePlugin(root, u"intruder"_s, commandPlugin(body));
        writeGoodPlugin(root);

        FakeApi api;
        Host host(&api);
        QSignalSpy logged(&host, &Host::logged);
        host.load({root.path()});
        QCOMPARE(pluginInfo(host, u"intruder"_s).error, QString());
        host.run(u"intruder.run"_s);

        QVERIFY(!pluginInfo(host, u"intruder"_s).error.isEmpty());
        QCOMPARE(messagesFor(logged, u"intruder"_s).size(), 1);
        QVERIFY(!QFile::exists(marker));
        QVERIFY(QFile::exists(victim));
        QVERIFY(!api.notifications.contains(u"escaped"_s));

        host.run(u"good.ping"_s);
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));
    }

    void safeLibrariesStayAvailable()
    {
        QTemporaryDir root;
        writePlugin(root, u"probe"_s, commandPlugin(R"(
          local parts = {
            string.format("%03d", 7), table.concat({ "a", "b" }, "+"), tostring(math.max(2, 9)), utf8.char(233),
            type(os.time()), type(os.clock()), os.date("!%Y", 0),
            tostring(io), tostring(debug), tostring(package), tostring(os.execute), tostring(os.getenv),
            tostring(coroutine),
          }
          lectern.notify(table.concat(parts, " "))
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"probe.run"_s);
        QCOMPARE(pluginInfo(host, u"probe"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({u"007 a+b 9 é number number 1970 nil nil nil nil nil nil"_s}));
    }

    void runawayScriptsAreStopped_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::newRow("loop") << QByteArray("while true do end");
        QTest::newRow("loop that catches its errors")
            << QByteArray("while true do pcall(function() while true do end end) end");
        QTest::newRow("endless tail calls") << QByteArray("local function f() return f() end\nreturn f()");
        // One library call that would run for many seconds: stock Lua takes 18 s for the first.
        QTest::newRow("backtracking find") << QByteArray("string.rep('a', 3000):find('.-.-b')");
        QTest::newRow("backtracking match") << QByteArray("string.match(string.rep('a', 3000), '.-.-b')");
        QTest::newRow("backtracking gmatch") << QByteArray("for _ in string.rep('a', 3000):gmatch('.-.-b') do end");
        QTest::newRow("backtracking gsub") << QByteArray("string.gsub(string.rep('a', 3000), '.-.-b', '')");
        QTest::newRow("quadratic plain find")
            << QByteArray("string.rep('a', 1 << 22):find(string.rep('a', 1 << 21) .. 'b', 1, true)");
        QTest::newRow("backtracking that catches its errors")
            << QByteArray("while true do pcall(string.find, string.rep('a', 3000), '.-.-b') end");
        // Table functions whose loops a plugin sizes at will. Stock Lua runs the first four for
        // years, and the sort for 1.1 s.
        QTest::newRow("move over a huge range") << QByteArray("table.move({}, 1, 1 << 62, 2)");
        QTest::newRow("insert below a huge length")
            << QByteArray("table.insert(setmetatable({}, { __len = function() return 1 << 40 end }), 1, 'x')");
        QTest::newRow("remove below a huge length")
            << QByteArray("table.remove(setmetatable({}, { __len = function() return 1 << 40 end }), 1)");
        QTest::newRow("concat of a huge range")
            << QByteArray("table.concat(setmetatable({}, { __index = table.concat }), '', 1, 1 << 40)");
        QTest::newRow("sort of millions of numbers")
            << QByteArray("local t = table.create(3000000) for i = 1, 3000000 do t[i] = i * 7919 % 3000017 end "
                          "table.sort(t)");
        // A library function called back a million times: stock Lua takes 32 s.
        QTest::newRow("sort with a slow C comparator")
            << QByteArray("local t = table.create(1000000) for i = 1, 1000000 do t[i] = 20000 end table.sort(t, string.rep)");
        // Hundreds of calls fit between two instruction counts: the count alone took 1.6 s.
        QTest::newRow("loop of slow library calls")
            << QByteArray("local s = string.rep('x', 1 << 22) while true do local r = string.format('%q', s) end");
        // One instruction on a long string runs for milliseconds, and a thousand of them fit
        // between two instruction counts.
        QTest::newRow("loop of slow comparisons")
            << QByteArray("local a, b = string.rep('a', 1 << 21), string.rep('a', 1 << 21) "
                          "while true do if a < b then end end");
        QTest::newRow("loop of slow number conversions")
            << QByteArray("local s = string.rep('0', 1 << 22) .. '1' while true do local n = s + 0 end");
        QTest::newRow("loop of slow table keys") << kSlowInstructions;
    }

    void runawayScriptsAreStopped()
    {
        QFETCH(QByteArray, body);
        QTemporaryDir root;
        writePlugin(root, u"spinner"_s, commandPlugin(body));
        writeGoodPlugin(root);
        FakeApi api;
        Host host(&api);
        QSignalSpy logged(&host, &Host::logged);
        host.load({root.path()});

        QElapsedTimer timer;
        timer.start();
        host.run(u"spinner.run"_s);
        const qint64 elapsed = timer.elapsed();

        QVERIFY2(elapsed < 1000, qPrintable(u"took %1 ms"_s.arg(elapsed)));
        const QString error = pluginInfo(host, u"spinner"_s).error;
        QVERIFY2(error.contains(u"ran too long"_s), qPrintable(error));
        QCOMPARE(pluginInfo(host, u"spinner"_s).stop, Stop::RanTooLong);
        QCOMPARE(pluginInfo(host, u"good"_s).stop, Stop::None);
        QCOMPARE(messagesFor(logged, u"spinner"_s).size(), 1);
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
        host.run(u"good.ping"_s);
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));

        // The stopped plugin stays stopped: its command runs nothing until a reload.
        host.run(u"spinner.run"_s);
        QCOMPARE(pluginInfo(host, u"spinner"_s).error, error);
        QCOMPARE(messagesFor(logged, u"spinner"_s).size(), 1);
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));
    }

    void runawayLoadIsStopped_data()
    {
        QTest::addColumn<QByteArray>("source");
        QTest::newRow("loop") << QByteArray("while true do end\nreturn {}");
        // Without a guard this would freeze the reader at every start, before it could be turned off.
        QTest::newRow("move over a huge range") << QByteArray("table.move({}, 1, 2^62, 2)\nreturn {}");
    }

    void runawayLoadIsStopped()
    {
        QFETCH(QByteArray, source);
        QTemporaryDir root;
        writePlugin(root, u"spinner"_s, source);
        writeGoodPlugin(root);
        FakeApi api;
        Host host(&api);

        QElapsedTimer timer;
        timer.start();
        host.load({root.path()});
        const qint64 elapsed = timer.elapsed();

        QVERIFY2(elapsed < 1000, qPrintable(u"took %1 ms"_s.arg(elapsed)));
        QVERIFY(pluginInfo(host, u"spinner"_s).error.contains(u"ran too long"_s));
        QCOMPARE(pluginInfo(host, u"good"_s).error, QString());
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
    }

    void memoryHogsAreStopped_data()
    {
        QTest::addColumn<QByteArray>("body");
        // The megabyte is made once: making it each time took 0.2 to 0.5 s on a busy machine,
        // and the time limit ended the row before the memory limit could.
        QTest::newRow("growing table")
            << QByteArray("local mb, t = string.rep('x', 1 << 20), {} while true do t[#t + 1] = mb .. #t end");
        QTest::newRow("doubling string") << QByteArray("local s = 'x' while true do s = s .. s end");
        QTest::newRow("one huge string") << QByteArray("local s = string.rep('x', 1 << 30)");
    }

    void memoryHogsAreStopped()
    {
        QFETCH(QByteArray, body);
        QTemporaryDir root;
        writePlugin(root, u"hog"_s, commandPlugin(body));
        writeGoodPlugin(root);
        FakeApi api;
        Host host(&api);
        QSignalSpy logged(&host, &Host::logged);
        host.load({root.path()});
        host.run(u"hog.run"_s);

        const QString error = pluginInfo(host, u"hog"_s).error;
        QVERIFY2(error.contains(u"memory"_s), qPrintable(error));
        QCOMPARE(pluginInfo(host, u"hog"_s).stop, Stop::OutOfMemory);
        QCOMPARE(messagesFor(logged, u"hog"_s).size(), 1);
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
        host.run(u"good.ping"_s);
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));
    }

    void badPluginsGetReadableErrors_data()
    {
        QTest::addColumn<QByteArray>("source");
        QTest::addColumn<QString>("error");
        QTest::newRow("syntax error") << QByteArray("return { name = 'x'") << u"broken/plugin.lua:1: '}' expected"_s;
        QTest::newRow("returns a number") << QByteArray("return 42") << u"plugin.lua must return a table, not number"_s;
        QTest::newRow("returns nothing") << QByteArray("local x = 1") << u"plugin.lua must return a table, not nil"_s;
        QTest::newRow("command without run") << QByteArray("return { commands = { { id = 'go', title = 'Go' } } }")
                                             << u"command 'go' has no run function"_s;
        QTest::newRow("run is not a function") << QByteArray("return { commands = { { id = 'go', run = 'go' } } }")
                                               << u"command 'go': run must be a function, not string"_s;
        QTest::newRow("name is not a string") << QByteArray("return { name = 7 }") << u"name must be a string, not number"_s;
        QTest::newRow("commands is not a table")
            << QByteArray("return { commands = 'go' }") << u"commands must be a list of tables, not string"_s;
        QTest::newRow("command is not a table")
            << QByteArray("return { commands = { 'go' } }") << u"commands[1] must be a table, not string"_s;
        QTest::newRow("command without id")
            << QByteArray("return { commands = { { run = function() end } } }") << u"commands[1] needs an id"_s;
        QTest::newRow("title is not a string")
            << QByteArray("return { commands = { { id = 'go', title = false, run = function() end } } }")
            << u"command 'go': title must be a string, not boolean"_s;
        QTest::newRow("command declared twice")
            << QByteArray("return { commands = { { id = 'go', run = print }, { id = 'go', run = print } } }")
            << u"command 'go' is declared twice"_s;
        QTest::newRow("on is not a table")
            << QByteArray("return { on = print }") << u"on must be a table of event handlers, not function"_s;
        QTest::newRow("handler is not a function")
            << QByteArray("return { on = { page_changed = true } }") << u"on.page_changed must be a function, not boolean"_s;
        QTest::newRow("error while loading")
            << QByteArray("error('broken on purpose')") << u"broken/plugin.lua:1: broken on purpose"_s;
        // What a plugin declares has a size. The plugin page draws every field and every command.
        QTest::newRow("too many commands")
            << QByteArray("local c = {} for i = 1, 101 do c[i] = { id = 'c' .. i, run = print } end return { commands = c }")
            << u"a plugin may declare at most 100 commands, not 101"_s;
        QTest::newRow("too many handlers")
            << QByteArray("local on = {} for i = 1, 33 do on['e' .. i] = print end return { on = on }")
            << u"a plugin may handle at most 32 events"_s;
        QTest::newRow("long name") << QByteArray("return { name = string.rep('n', 201) }") << u"name is longer than 200 bytes"_s;
        QTest::newRow("long version")
            << QByteArray("return { version = string.rep('1', 201) }") << u"version is longer than 200 bytes"_s;
        QTest::newRow("long author")
            << QByteArray("return { author = string.rep('a', 201) }") << u"author is longer than 200 bytes"_s;
        QTest::newRow("long description")
            << QByteArray("return { description = string.rep('d', 2001) }") << u"description is longer than 2000 bytes"_s;
        QTest::newRow("long command id")
            << QByteArray("return { commands = { { id = string.rep('i', 201), run = print } } }")
            << u"commands[1].id is longer than 200 bytes"_s;
        QTest::newRow("long command title")
            << QByteArray("return { commands = { { id = 'go', title = string.rep('t', 201), run = print } } }")
            << u"command 'go': title is longer than 200 bytes"_s;
        QTest::newRow("long shortcut")
            << QByteArray("return { commands = { { id = 'go', shortcut = string.rep('s', 201), run = print } } }")
            << u"command 'go': shortcut is longer than 200 bytes"_s;
        QTest::newRow("long event name")
            << QByteArray("return { on = { [string.rep('e', 201)] = print } }") << u"on: an event name is longer than 200 bytes"_s;
        QTest::newRow("plugin.lua over 1 MiB")
            << QByteArray("return {}\n") + QByteArray(1 << 20, '-') << u"plugin.lua is larger than 1 MiB"_s;
        QTest::newRow("a long token in a syntax error")
            << QByteArray("return 1 ") + QByteArray(500000, 'x') << u"broken/plugin.lua:1:"_s;
    }

    void badPluginsGetReadableErrors()
    {
        QFETCH(QByteArray, source);
        QFETCH(QString, error);
        QTemporaryDir root;
        writePlugin(root, u"broken"_s, source);
        writeGoodPlugin(root);
        FakeApi api;
        Host host(&api);
        QSignalSpy logged(&host, &Host::logged);
        host.load({root.path()});

        const QString message = pluginInfo(host, u"broken"_s).error;
        QVERIFY2(message.contains(error), qPrintable(message.left(300)));
        QVERIFY2(!message.contains(u'\n'), qPrintable(message.left(300)));
        QVERIFY2(message.size() <= 4097, qPrintable(u"the error is %1 characters long"_s.arg(message.size())));
        const QStringList messages = messagesFor(logged, u"broken"_s);
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages.first().contains(error));

        QCOMPARE(pluginInfo(host, u"good"_s).error, QString());
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
        host.run(u"good.ping"_s);
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));
    }

    void scriptErrorsStopOnlyThatPlugin()
    {
        QTemporaryDir root;
        writePlugin(root, u"faulty"_s, "return { commands = {\n  { id = 'run', run = function()\n    error('boom')\n  end } } }\n");
        writeGoodPlugin(root);
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        QSignalSpy logged(&host, &Host::logged);
        QSignalSpy pluginsChanged(&host, &Host::pluginsChanged);
        QSignalSpy commandsChanged(&host, &Host::commandsChanged);

        host.run(u"faulty.run"_s);

        QCOMPARE(pluginInfo(host, u"faulty"_s).error, u"faulty/plugin.lua:3: boom"_s);
        const QStringList messages = messagesFor(logged, u"faulty"_s);
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages.first().startsWith(u"faulty/plugin.lua:3: boom"_s));
        QVERIFY(messages.first().contains(u"stack traceback"_s));
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
        QCOMPARE(pluginsChanged.count(), 1);
        QCOMPARE(commandsChanged.count(), 1);

        host.run(u"good.ping"_s);
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));

        host.load({root.path()}); // A new load gives the plugin another chance.
        QCOMPARE(pluginInfo(host, u"faulty"_s).error, QString());
        QVERIFY(commandIds(host).contains(u"faulty.run"_s));
    }

    void logCarriesPluginIdAndMessage()
    {
        QTemporaryDir root;
        writePlugin(root, u"talker"_s, commandPlugin("lectern.log('hello from lua') print('two', 2, nil, true)"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        QSignalSpy logged(&host, &Host::logged);
        host.run(u"talker.run"_s);

        QCOMPARE(logged.count(), 2);
        QCOMPARE(logged.at(0), QVariantList({u"talker"_s, u"hello from lua"_s}));
        QCOMPARE(logged.at(1), QVariantList({u"talker"_s, u"two\t2\tnil\ttrue"_s}));
        QVERIFY(api.notifications.isEmpty());
    }

    void unknownCommandIsLogged()
    {
        FakeApi api;
        Host host(&api);
        QSignalSpy logged(&host, &Host::logged);
        host.load({});
        host.run(u"nobody.nothing"_s);
        host.emitEvent(u"page_changed"_s, {{u"page"_s, 1}});

        QCOMPARE(logged.count(), 1);
        QCOMPARE(logged.at(0).at(0).toString(), QString());
        QVERIFY(logged.at(0).at(1).toString().contains(u"nobody.nothing"_s));
        QVERIFY(api.notifications.isEmpty());
    }

    void disabledPluginsAreSilent()
    {
        QTemporaryDir root;
        writePlugin(root, u"toggled"_s, R"(
return {
  commands = { { id = "run", run = function() lectern.notify("command ran") end } },
  on = { page_changed = function() lectern.notify("handler ran") end },
})");
        writeGoodPlugin(root);
        FakeApi api;
        api.pages = numberedPages(2);
        Host host(&api);
        host.load({root.path()});
        QSignalSpy pluginsChanged(&host, &Host::pluginsChanged);
        QSignalSpy commandsChanged(&host, &Host::commandsChanged);

        host.setEnabled(u"toggled"_s, false);
        QVERIFY(!pluginInfo(host, u"toggled"_s).enabled);
        QVERIFY(pluginInfo(host, u"good"_s).enabled);
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
        QCOMPARE(pluginsChanged.count(), 1);
        QCOMPARE(commandsChanged.count(), 1);

        host.run(u"toggled.run"_s);
        host.emitEvent(u"page_changed"_s, {{u"page"_s, 0}});
        QVERIFY(api.notifications.isEmpty());

        host.setEnabled(u"toggled"_s, false); // Already disabled: nothing changes.
        QCOMPARE(pluginsChanged.count(), 1);

        host.setEnabled(u"toggled"_s, true);
        QVERIFY(pluginInfo(host, u"toggled"_s).enabled);
        QVERIFY(commandIds(host).contains(u"toggled.run"_s));
        host.run(u"toggled.run"_s);
        host.emitEvent(u"page_changed"_s, {{u"page"_s, 0}});
        QCOMPARE(api.notifications, QStringList({u"command ran"_s, u"handler ran"_s}));
    }

    void choicesAndStorageSurviveANewHost()
    {
        QTemporaryDir root;
        QTemporaryDir config;
        const QString stateFile = config.filePath(u"not-yet-there/plugins.json"_s);
        writePlugin(root, u"keeper"_s, R"(
return {
  commands = {
    { id = "remember", run = function()
        lectern.storage.set("colour", "teal")
        lectern.storage.set("count", 3)
        lectern.storage.set("gone", "soon")
        lectern.storage.set("gone", nil)
      end },
    { id = "recall", run = function()
        lectern.notify(table.concat({ tostring(lectern.storage.get("colour")), tostring(lectern.storage.get("count")),
          tostring(lectern.storage.get("gone")) }, "|"))
      end },
  },
})");
        writePlugin(root, u"neighbour"_s, commandPlugin("lectern.notify(tostring(lectern.storage.get('colour')))"));
        writePlugin(root, u"muted"_s, commandPlugin("lectern.notify('muted ran')"));

        FakeApi api;
        {
            Host host(&api, stateFile);
            host.load({root.path()});
            host.run(u"keeper.remember"_s);
            host.run(u"keeper.recall"_s);
            host.setEnabled(u"muted"_s, false);
        }
        QCOMPARE(api.notifications, QStringList({u"teal|3|nil"_s}));

        Host host(&api, stateFile);
        host.load({root.path()});
        QVERIFY(!pluginInfo(host, u"muted"_s).enabled);
        QVERIFY(!commandIds(host).contains(u"muted.run"_s));
        host.run(u"keeper.recall"_s);
        host.run(u"neighbour.run"_s); // Storage belongs to one plugin.
        QCOMPARE(api.notifications, QStringList({u"teal|3|nil"_s, u"teal|3|nil"_s, u"nil"_s}));
    }

    void storageIsCapped()
    {
        QTemporaryDir root;
        QTemporaryDir config;
        const QString stateFile = config.filePath(u"plugins.json"_s);
        // The cap counts keys and values in UTF-8 bytes: 1 MiB is 1048576 of them.
        writePlugin(root, u"hoarder"_s, R"(
local function try(key, size)
  local ok, err = pcall(lectern.storage.set, key, size and string.rep("x", size))
  lectern.notify(key .. " " .. tostring(size) .. ": " .. (ok and "stored" or err))
end
local function show()
  for _, key in ipairs({ "a", "c" }) do
    local value = lectern.storage.get(key)
    lectern.notify(key .. " holds " .. (value and rawlen(value) or "nothing"))
  end
end
return { commands = {
  { id = "fill", run = function()
      try("a", 1048575)
      try("b", 0)
      try("a", 2097152)
      show()
      try("a", 1048574)
      try("b", 0)
      try("a", nil)
      try("c", 1048575)
      try("c", 1048574)
      lectern.storage.set("d", "x")
    end },
  { id = "show", run = show },
}})");
        writePlugin(root, u"neighbour"_s, commandPlugin("lectern.storage.set('a', string.rep('y', 1048575)) lectern.notify('neighbour stored')"));
        FakeApi api;
        {
            Host host(&api, stateFile);
            host.load({root.path()});
            host.run(u"hoarder.fill"_s);
            host.run(u"neighbour.run"_s);
            const QString error = pluginInfo(host, u"hoarder"_s).error;
            QVERIFY2(error.endsWith(u"storage is full: a plugin may store 1 MiB of keys and values, in at most 10000 keys"_s), qPrintable(error));
            QVERIFY2(error.startsWith(u"hoarder/plugin.lua:"_s), qPrintable(error));
        }
        const QString full = u"storage is full: a plugin may store 1 MiB of keys and values, in at most 10000 keys"_s;
        QCOMPARE(api.notifications, QStringList({
            u"a 1048575: stored"_s,
            u"b 0: "_s + full,
            u"a 2097152: "_s + full,
            u"a holds 1048575"_s,
            u"c holds nothing"_s,
            u"a 1048574: stored"_s,
            u"b 0: stored"_s,
            u"a nil: stored"_s,
            u"c 1048575: "_s + full,
            u"c 1048574: stored"_s,
            u"neighbour stored"_s,
        }));

        // What was stored survives, and a refused value changed nothing.
        Host host(&api, stateFile);
        host.load({root.path()});
        api.notifications.clear();
        host.run(u"hoarder.show"_s);
        QCOMPARE(api.notifications, QStringList({u"a holds nothing"_s, u"c holds 1048574"_s}));
    }

    void storageCapsTheNumberOfKeys()
    {
        QTemporaryDir root;
        QTemporaryDir config;
        const QString stateFile = config.filePath(u"plugins.json"_s);
        QJsonObject values;
        for (int i = 1; i < 10000; ++i)
            values.insert(u"k%1"_s.arg(i, 5, 10, QLatin1Char('0')), u"v"_s);
        writeFile(stateFile, QJsonDocument(QJsonObject{{u"storage"_s, QJsonObject{{u"counter"_s, values}}}}).toJson());
        writePlugin(root, u"counter"_s, commandPlugin(R"(
local function try(key, value)
  local ok, err = pcall(lectern.storage.set, key, value)
  lectern.notify(key .. ": " .. (ok and "stored" or err))
end
try("k10000", "v")
try("k10001", "v")
try("k00001", "changed")
try("k00002", nil)
try("k10001", "v")
lectern.notify(tostring(lectern.storage.get("k00001")) .. " " .. tostring(lectern.storage.get("k09999")))
)"));
        FakeApi api;
        Host host(&api, stateFile);
        host.load({root.path()});
        host.run(u"counter.run"_s);
        QCOMPARE(pluginInfo(host, u"counter"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({
            u"k10000: stored"_s,
            u"k10001: storage is full: a plugin may store 1 MiB of keys and values, in at most 10000 keys"_s,
            u"k00001: stored"_s,
            u"k00002: stored"_s,
            u"k10001: stored"_s,
            u"changed v"_s,
        }));
    }

    void dateFormatsAreBounded()
    {
        QTemporaryDir root;
        writePlugin(root, u"clock"_s, commandPlugin(R"(
lectern.notify(tostring(rawlen(os.date("!" .. string.rep("%Y", 511) .. "x", 0))))
local ok, err = pcall(function() return os.date(string.rep("x", 1025)) end)
lectern.notify(tostring(ok) .. " " .. err)
local ok2, err2 = pcall(function() return os.date("%Ez") end)
lectern.notify(tostring(ok2) .. " " .. err2)
)"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"clock.run"_s);
        QCOMPARE(pluginInfo(host, u"clock"_s).error, QString());
        QCOMPARE(api.notifications.size(), 3);
        QCOMPARE(api.notifications.at(0), u"2045"_s);
        QVERIFY2(api.notifications.at(1).endsWith(u"bad argument #1 to 'date' (format is longer than 1024 bytes)"_s),
                 qPrintable(api.notifications.at(1)));
        // Lua's own checks still run, and name the same function.
        QVERIFY2(api.notifications.at(2).endsWith(u"bad argument #1 to 'date' (invalid conversion specifier '%Ez')"_s),
                 qPrintable(api.notifications.at(2)));
    }

    // A plugin that declares more than the app can draw must fail fast. Before the limit, 20,000
    // commands held the window for 29 s at every start and took 2.7 GB.
    void aHugeManifestIsRefusedAtOnce()
    {
        QTemporaryDir root;
        writePlugin(root, u"many"_s,
                    "local c = {} for i = 1, 30000 do c[i] = { id = 'c' .. i, title = 'Command ' .. i, run = print } end\n"
                    "return { name = 'Many', commands = c }\n");
        writeGoodPlugin(root);
        FakeApi api;
        Host host(&api);

        QElapsedTimer timer;
        timer.start();
        host.load({root.path()});
        const qint64 elapsed = timer.elapsed();

        QVERIFY2(elapsed < 1000, qPrintable(u"took %1 ms"_s.arg(elapsed)));
        QVERIFY2(pluginInfo(host, u"many"_s).error.contains(u"at most 100 commands, not 30000"_s),
                 qPrintable(pluginInfo(host, u"many"_s).error));
        QCOMPARE(commandIds(host), QStringList({u"good.ping"_s}));
    }

    void aPluginAtTheManifestLimitsLoads()
    {
        QTemporaryDir root;
        writePlugin(root, u"full"_s, R"(
local commands, on = {}, {}
for i = 1, 100 do commands[i] = { id = string.rep("i", 197) .. string.format("%03d", i), title = string.rep("t", 200), run = print } end
for i = 1, 32 do on["event" .. i] = print end
return { name = string.rep("n", 200), version = string.rep("1", 200), author = string.rep("a", 200),
         description = string.rep("d", 2000), commands = commands, on = on }
)");
        FakeApi api;
        Host host(&api);
        host.load({root.path()});

        const PluginInfo info = pluginInfo(host, u"full"_s);
        QCOMPARE(info.error, QString());
        QCOMPARE(info.name.size(), 200);
        QCOMPARE(info.description.size(), 2000);
        QCOMPARE(host.commands().size(), 100);
    }

    // Text for the reader's eyes is cut, and the plugin keeps running: a long notice is no reason
    // to stop a plugin. Uncut, a 4 MiB log line or error message grew the app past 3 GB.
    void longTextForDisplayIsCut()
    {
        QTemporaryDir root;
        writePlugin(root, u"talker"_s, commandPlugin(R"(
          local long = string.rep("x", 1 << 20)
          lectern.notify(long)
          lectern.log(long)
          print(long, long)
          lectern.show_panel(long, "body")
          lectern.notify(string.rep("é", 3000))
          lectern.notify(string.rep("y", 4096))
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        QSignalSpy logged(&host, &Host::logged);
        host.run(u"talker.run"_s);

        QCOMPARE(pluginInfo(host, u"talker"_s).error, QString());
        const QString cut = QString(4096, u'x') + u'…';
        QCOMPARE(api.notifications.size(), 3);
        QCOMPARE(api.notifications.at(0), cut);
        QCOMPARE(messagesFor(logged, u"talker"_s), QStringList({cut, cut}));
        QCOMPARE(api.panels, QList<QStringList>({{cut, u"body"_s}}));
        // Cut between two characters, never inside one: 2048 times "é" is 4096 bytes.
        QCOMPARE(api.notifications.at(1), QString(2048, u'é') + u'…');
        // At the limit, nothing is cut and nothing is added.
        QCOMPARE(api.notifications.at(2), QString(4096, u'y'));
    }

    void longErrorMessagesAreCut()
    {
        QTemporaryDir root;
        writePlugin(root, u"shouter"_s, commandPlugin("error(string.rep('x', 4 << 20))"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        QSignalSpy logged(&host, &Host::logged);
        host.run(u"shouter.run"_s);

        const QString error = pluginInfo(host, u"shouter"_s).error;
        QVERIFY2(error.startsWith(u"shouter/plugin.lua:2: xxxx"_s), qPrintable(error.left(100)));
        QVERIFY2(error.size() <= 4097, qPrintable(u"the error is %1 characters long"_s.arg(error.size())));
        QVERIFY(error.endsWith(u'…'));
        // The log line keeps the traceback after the cut message.
        const QStringList messages = messagesFor(logged, u"shouter"_s);
        QCOMPARE(messages.size(), 1);
        QVERIFY2(messages.first().size() <= 4097 + 2000, qPrintable(u"the log line is %1 characters long"_s.arg(messages.first().size())));
        QVERIFY(messages.first().contains(u"stack traceback"_s));
        QCOMPARE(pluginInfo(host, u"shouter"_s).stop, Stop::Error);
    }

    // A traceback names functions, and a name can be as long as the file.
    void aLongFunctionNameDoesNotFloodTheLog()
    {
        QTemporaryDir root;
        const QByteArray name(200000, 'f');
        writePlugin(root, u"namer"_s,
                    "local function " + name + "() error('named') end\n"
                    "return { commands = { { id = 'run', run = function() " + name + "() end } } }\n");
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        QSignalSpy logged(&host, &Host::logged);
        host.run(u"namer.run"_s);

        QCOMPARE(pluginInfo(host, u"namer"_s).error, u"namer/plugin.lua:1: named"_s);
        const QStringList messages = messagesFor(logged, u"namer"_s);
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages.first().contains(u"stack traceback"_s));
        QVERIFY2(messages.first().size() <= 2 * 4097, qPrintable(u"the log line is %1 characters long"_s.arg(messages.first().size())));
    }

    // Text the reader keeps is never cut: over the limit, the call fails and nothing is copied or
    // saved.
    void oversizedDataIsRefused_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QString>("error");
        const QByteArray big = "local big = string.rep('x', (16 << 20) + 1) ";
        QTest::newRow("clipboard") << big + "lectern.set_clipboard(big)"
                                   << u"bad argument #1 to 'set_clipboard' (text is longer than 16 MiB)"_s;
        QTest::newRow("saved text") << big + "lectern.save_text('notes.md', big)"
                                    << u"bad argument #2 to 'save_text' (text is longer than 16 MiB)"_s;
        QTest::newRow("panel text") << big + "lectern.show_panel('Title', big)"
                                    << u"bad argument #2 to 'show_panel' (text is longer than 16 MiB)"_s;
        QTest::newRow("file name") << QByteArray("lectern.save_text(string.rep('n', 256), 'text')")
                                   << u"bad argument #1 to 'save_text' (name is longer than 255 bytes)"_s;
    }

    void oversizedDataIsRefused()
    {
        QFETCH(QByteArray, body);
        QFETCH(QString, error);
        QTemporaryDir root;
        writePlugin(root, u"bulk"_s, commandPlugin(body));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"bulk.run"_s);

        QVERIFY2(pluginInfo(host, u"bulk"_s).error.endsWith(error), qPrintable(pluginInfo(host, u"bulk"_s).error));
        QCOMPARE(pluginInfo(host, u"bulk"_s).stop, Stop::Error);
        QVERIFY(api.clipboard.isEmpty());
        QVERIFY(api.saved.isEmpty());
        QVERIFY(api.panels.isEmpty());
    }

    void dataAtTheLimitPasses()
    {
        QTemporaryDir root;
        writePlugin(root, u"bulk"_s, commandPlugin(R"(
          local big = string.rep("x", 16 << 20)
          lectern.set_clipboard(big)
          lectern.save_text(string.rep("n", 255), "text")
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"bulk.run"_s);

        QCOMPARE(pluginInfo(host, u"bulk"_s).error, QString());
        QCOMPARE(api.clipboard.size(), 1);
        QCOMPARE(api.clipboard.first().size(), 16 << 20);
        QCOMPARE(api.saved, QList<QStringList>({{QString(255, u'n'), u"text"_s}}));
    }

    // Storage refused a value over its limit only after the value was copied for the host: 60 MiB
    // cost 100 to 220 ms and 180 MiB each time. Eighty such copies do not fit in the time limit.
    void storingTooMuchIsRefusedBeforeItIsCopied()
    {
        QTemporaryDir root;
        writePlugin(root, u"hoard"_s, commandPlugin(R"(
          local big = string.rep(string.rep("x", 1 << 20), 30)
          local refused = 0
          for i = 1, 40 do
            if not pcall(lectern.storage.set, "key", big) then refused = refused + 1 end
            if not pcall(lectern.storage.set, big, "value") then refused = refused + 1 end
          end
          lectern.storage.set(big, nil)
          lectern.notify(refused .. " " .. tostring(lectern.storage.get(big)))
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"hoard.run"_s);

        QCOMPARE(pluginInfo(host, u"hoard"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({u"80 nil"_s}));
    }

    // Lua compares strings with strcoll and prints numbers with printf, so both follow the
    // reader's locale unless the host sets one. In en_US.UTF-8 one comparison of a 60 MiB string
    // held the window for 2 s, and a plugin sorted and printed differently on each machine.
    void stringsCompareByByteInAnyLocale()
    {
        const QByteArray before = std::setlocale(LC_COLLATE, nullptr);
        const auto restore = qScopeGuard([&before] { std::setlocale(LC_COLLATE, before.constData()); });
        if (!chooseLocale(LC_COLLATE, {"en_US.UTF-8"}))
            QSKIP("This machine has no en_US.UTF-8 locale.");
        QVERIFY2(std::strcoll("B", "a") > 0, "en_US.UTF-8 should sort B after a");

        QTemporaryDir root;
        writePlugin(root, u"sorter"_s, commandPlugin(R"(
          local names = { "b", "B", "a", "A", "é" }
          table.sort(names)
          lectern.notify(tostring("B" < "a") .. " " .. table.concat(names, " "))
          local long = string.rep(string.rep("a", 1 << 20), 32)
          lectern.notify(tostring(long < long))
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"sorter.run"_s);

        // Under en_US rules the comparison of 32 MiB alone passes the time limit.
        QCOMPARE(pluginInfo(host, u"sorter"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({u"true A B a b é"_s, u"false"_s}));
        // The program's own locale is back once the call returns.
        QVERIFY(std::strcoll("B", "a") > 0);
    }

    void numbersPrintWithAPointInAnyLocale()
    {
        const QByteArray before = std::setlocale(LC_NUMERIC, nullptr);
        const auto restore = qScopeGuard([&before] { std::setlocale(LC_NUMERIC, before.constData()); });
        if (!chooseLocale(LC_NUMERIC, {"de_DE.UTF-8", "fr_FR.UTF-8", "es_ES.UTF-8", "it_IT.UTF-8", "pt_BR.UTF-8", "ru_RU.UTF-8"}))
            QSKIP("This machine has no locale that writes numbers with a comma.");
        char printed[16];
        std::snprintf(printed, sizeof printed, "%.1f", 1.5);
        QCOMPARE(QByteArray(printed), QByteArray("1,5"));

        QTemporaryDir root;
        writePlugin(root, u"counter"_s, commandPlugin(R"(
          lectern.notify(tostring(1.5) .. " " .. string.format("%.2f", 2.5) .. " " .. tostring(tonumber("1,5")) .. " " .. ("7.25" + 0))
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"counter.run"_s);

        QCOMPARE(pluginInfo(host, u"counter"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({u"1.5 2.50 nil 7.25"_s}));
        std::snprintf(printed, sizeof printed, "%.1f", 1.5);
        QCOMPARE(QByteArray(printed), QByteArray("1,5"));
    }

    // Lua names the functions in a traceback by searching the library tables, once per frame. A
    // plugin can fill those with millions of entries: 3,000,000 held the window for 133 ms after
    // the error, where no time limit reaches. The fastest of three runs keeps a busy machine
    // from failing the test.
    void aTracebackDoesNotWalkWhatThePluginStored()
    {
        QTemporaryDir root;
        writePlugin(root, u"hoarder"_s, R"(
for i = 1, 1000000 do _G[i] = true end
local function deep(n) if n == 0 then error("deep") end return deep(n - 1) + 0 end
return { commands = { { id = "run", run = function() deep(30) end } } }
)");
        FakeApi api;
        Host host(&api);
        qint64 fastest = std::numeric_limits<qint64>::max();
        for (int attempt = 0; attempt < 3; ++attempt) {
            host.load({root.path()});
            QCOMPARE(pluginInfo(host, u"hoarder"_s).error, QString());
            QElapsedTimer timer;
            timer.start();
            host.run(u"hoarder.run"_s);
            fastest = std::min(fastest, timer.nsecsElapsed() / 1000);
            QVERIFY2(pluginInfo(host, u"hoarder"_s).error.endsWith(u": deep"_s), qPrintable(pluginInfo(host, u"hoarder"_s).error));
        }
        QVERIFY2(fastest < 10'000, qPrintable(u"the failing call took %1 microseconds at best"_s.arg(fastest)));
    }

    void errorsStillNameLibraryFunctions()
    {
        QTemporaryDir root;
        writePlugin(root, u"namer"_s, commandPlugin(R"(
          local ok, message = pcall(string.rep)
          lectern.notify(message)
          ok, message = pcall(string.find)
          lectern.notify(message)
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"namer.run"_s);
        QCOMPARE(pluginInfo(host, u"namer"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({u"bad argument #1 to 'string.rep' (string expected, got no value)"_s,
                                                 u"bad argument #1 to 'string.find' (string expected, got no value)"_s}));
    }

#ifdef Q_OS_LINUX
    // The timer that ends a call needs its signal delivered. A program started with that signal
    // blocked would fall back to counting instructions, without a word.
    void theTimeLimitHoldsWhenItsSignalStartsBlocked()
    {
        QTemporaryDir root;
        writePlugin(root, u"spinner"_s, commandPlugin(kSlowInstructions));
        qint64 elapsed = -1;
        Stop stop = Stop::None;
        std::thread worker([&] {
            sigset_t blocked;
            sigemptyset(&blocked);
            for (int signal = SIGRTMIN; signal <= SIGRTMAX; ++signal)
                sigaddset(&blocked, signal);
            pthread_sigmask(SIG_BLOCK, &blocked, nullptr);

            FakeApi api;
            Host host(&api);
            host.load({root.path()});
            QElapsedTimer timer;
            timer.start();
            host.run(u"spinner.run"_s);
            elapsed = timer.elapsed();
            stop = pluginInfo(host, u"spinner"_s).stop;
        });
        worker.join();
        QCOMPARE(stop, Stop::RanTooLong);
        QVERIFY2(elapsed < 1000, qPrintable(u"took %1 ms"_s.arg(elapsed)));
    }

    // The half second covers what the call does in lectern functions too. A call that passes it
    // there is stopped when the function returns.
    void timeSpentInLecternFunctionsCounts()
    {
        struct SlowApi : FakeApi {
            QString pageText(PageIndex page) const override
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(650));
                return FakeApi::pageText(page);
            }
        };
        QTemporaryDir root;
        writePlugin(root, u"reader"_s, commandPlugin("local text = lectern.page_text(1)\nlectern.notify(text)"));
        SlowApi api;
        api.pages = numberedPages(3);
        Host host(&api);
        host.load({root.path()});
        host.run(u"reader.run"_s);
        QCOMPARE(pluginInfo(host, u"reader"_s).stop, Stop::RanTooLong);
        QVERIFY(api.notifications.isEmpty());
    }
#endif

    void withoutStateFileStateLastsOneSession()
    {
        QTemporaryDir root;
        writePlugin(root, u"keeper"_s, R"(
return { commands = {
  { id = "remember", run = function() lectern.storage.set("colour", "teal") end },
  { id = "recall", run = function() lectern.notify(tostring(lectern.storage.get("colour"))) end },
}})");
        FakeApi api;
        {
            Host host(&api);
            host.load({root.path()});
            host.run(u"keeper.remember"_s);
            host.run(u"keeper.recall"_s);
        }
        Host host(&api);
        host.load({root.path()});
        host.run(u"keeper.recall"_s);
        QCOMPARE(api.notifications, QStringList({u"teal"_s, u"nil"_s}));
    }

    void damagedStateFileIsTolerated_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("not json") << QByteArray("{ this is not json");
        QTest::newRow("wrong shapes") << QByteArray(R"({"disabled": "muted", "storage": ["teal"]})");
        QTest::newRow("empty") << QByteArray();
    }

    void damagedStateFileIsTolerated()
    {
        QFETCH(QByteArray, content);
        QTemporaryDir root;
        QTemporaryDir config;
        const QString stateFile = config.filePath(u"plugins.json"_s);
        writeFile(stateFile, content);
        writePlugin(root, u"keeper"_s, commandPlugin("lectern.notify(tostring(lectern.storage.get('colour')))"));
        writePlugin(root, u"muted"_s, commandPlugin(""));

        FakeApi api;
        {
            Host host(&api, stateFile);
            host.load({root.path()});
            QCOMPARE(commandIds(host), QStringList({u"keeper.run"_s, u"muted.run"_s}));
            host.run(u"keeper.run"_s);
            QCOMPARE(api.notifications, QStringList({u"nil"_s}));
            host.setEnabled(u"muted"_s, false);
        }
        Host host(&api, stateFile);
        host.load({root.path()});
        QVERIFY(!pluginInfo(host, u"muted"_s).enabled);
    }

    // The guarded copies of Lua's library functions give the same results and errors as stock Lua.
    void libraryFunctionsMatchStockLua_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<qsizetype>("minimumCases");
        QTest::newRow("string patterns") << QStringLiteral(LECTERN_PATTERN_CASES) << qsizetype(15000);
        QTest::newRow("table functions") << QStringLiteral(LECTERN_TABLE_CASES) << qsizetype(3800);
    }

    void libraryFunctionsMatchStockLua()
    {
        QFETCH(QString, file);
        QFETCH(qsizetype, minimumCases);
        QFile cases(file);
        QVERIFY(cases.open(QIODevice::ReadOnly));
        const QByteArray source = cases.readAll();
        QTemporaryDir root;
        writePlugin(root, u"diff"_s, source);
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        for (int run = 0; run < 100 && (api.notifications.isEmpty() || api.notifications.last() != u"done"_s); ++run)
            host.run(u"diff.run"_s);
        QCOMPARE(pluginInfo(host, u"diff"_s).error, QString());

        const QStringList expected = stockNotifications(source);
        QVERIFY2(expected.size() > minimumCases, qPrintable(expected.value(0)));
        QCOMPARE(expected.last(), u"done"_s);
        // QCOMPARE prints the start of a line, and these lines differ far from their start.
        for (qsizetype i = 0; i < std::min(expected.size(), api.notifications.size()); ++i) {
            const QString &ours = api.notifications.at(i);
            const QString &stock = expected.at(i);
            if (ours == stock)
                continue;
            qsizetype at = 0;
            while (at < std::min(ours.size(), stock.size()) && ours.at(at) == stock.at(at))
                ++at;
            const qsizetype from = std::max<qsizetype>(0, at - 120);
            QFAIL(qPrintable(u"line %1 differs at character %2\n  ours:  %3\n  stock: %4"_s.arg(i + 1).arg(at).arg(
                ours.mid(from, 300), stock.mid(from, 300))));
        }
        QCOMPARE(api.notifications.size(), expected.size());
    }

    void pluginsDoNotShareGlobals()
    {
        QTemporaryDir root;
        writePlugin(root, u"left"_s, R"(
label = "left"
return { commands = {
  { id = "hide", run = function() secret = "left secret"; string.upper = function() return "hijacked" end end },
  { id = "show", run = function() lectern.notify(label .. " " .. tostring(secret)) end },
}})");
        writePlugin(root, u"right"_s, R"(
label = "right"
return { commands = {
  { id = "show", run = function() lectern.notify(label .. " " .. tostring(secret) .. " " .. ("x"):upper()) end },
}})");
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"left.hide"_s);
        host.run(u"left.show"_s);
        host.run(u"right.show"_s);
        QCOMPARE(api.notifications, QStringList({u"left left secret"_s, u"right nil X"_s}));
    }

    void examplePluginsLoad()
    {
        FakeApi api;
        Host host(&api);
        host.load({QStringLiteral(LECTERN_PLUGINS_DIR)});
        QCOMPARE(pluginIds(host), QStringList({u"export-highlights"_s, u"reading-time"_s, u"word-count"_s}));
        for (const PluginInfo &info : host.plugins()) {
            QVERIFY2(info.error.isEmpty(), qPrintable(info.error));
            QVERIFY(!info.description.isEmpty());
        }
        QCOMPARE(commandIds(host), QStringList({u"export-highlights.save"_s, u"export-highlights.copy"_s,
                                                u"reading-time.set-speed"_s, u"word-count.count"_s}));
    }

    void wordCountCountsPageAndSelection()
    {
        FakeApi api;
        api.pages = {u"Front matter\n"_s, u"The quick brown fox\njumps over the lazy dog.\n"_s, u"The end\n"_s};
        api.current = 1;
        Host host(&api);
        host.load({QStringLiteral(LECTERN_PLUGINS_DIR)});

        host.run(u"word-count.count"_s);
        api.selection = u"naïve café"_s;
        host.run(u"word-count.count"_s);

        QCOMPARE(api.notifications, QStringList({
                                        u"Page 2: 9 words, 36 characters"_s,
                                        u"Page 2: 9 words, 36 characters. Selection: 2 words, 9 characters"_s,
                                    }));
        QCOMPARE(api.textRequests, QList<PageIndex>({1, 1}));
        QCOMPARE(pluginInfo(host, u"word-count"_s).error, QString());
    }

    void exportHighlightsGroupsByPage()
    {
        FakeApi api;
        api.pages = numberedPages(5);
        api.marks = {
            mark(AnnotationKind::Highlight, 2, u"third page quote"_s),
            mark(AnnotationKind::Note, 0, {}, u"remember this"_s),
            mark(AnnotationKind::Underline, 0, u"underlined, not exported"_s),
            mark(AnnotationKind::Highlight, 0, u"opening line"_s, u"my comment"_s),
            mark(AnnotationKind::Highlight, 2, u"another\nquote"_s),
        };
        Host host(&api);
        host.load({QStringLiteral(LECTERN_PLUGINS_DIR)});

        host.run(u"export-highlights.save"_s);
        QCOMPARE(api.saved.size(), 1);
        QCOMPARE(api.saved[0][0], u"Attention highlights.md"_s);
        const QString text = api.saved[0][1];
        QVERIFY2(text.startsWith(u"# Highlights from Attention\n"_s), qPrintable(text));
        const qsizetype page1 = text.indexOf(u"## Page 1\n"_s);
        const qsizetype page3 = text.indexOf(u"## Page 3\n"_s);
        QVERIFY2(page1 >= 0 && page3 > page1, qPrintable(text));
        QVERIFY(!text.contains(u"## Page 2"_s));
        const QString first = text.mid(page1, page3 - page1);
        const QString third = text.mid(page3);
        QVERIFY2(first.contains(u"**Note:** remember this"_s), qPrintable(text));
        QVERIFY2(first.contains(u"> opening line\n\nmy comment"_s), qPrintable(text));
        QVERIFY2(third.contains(u"> third page quote"_s), qPrintable(text));
        QVERIFY2(third.contains(u"> another\n> quote"_s), qPrintable(text));
        QVERIFY(!text.contains(u"underlined"_s));

        host.run(u"export-highlights.copy"_s);
        QCOMPARE(api.clipboard, QStringList({text}));
        QCOMPARE(api.notifications, QStringList({u"Copied 4 highlights and notes as Markdown."_s}));

        api.marks.clear();
        host.run(u"export-highlights.save"_s);
        QCOMPARE(api.saved.size(), 1);
        QCOMPARE(api.notifications.last(), u"This document has no highlights or notes to export."_s);
        QCOMPARE(pluginInfo(host, u"export-highlights"_s).error, QString());
    }

    void readingTimeEstimatesAtMostOncePerMinute()
    {
        QTemporaryDir config;
        const QString stateFile = config.filePath(u"plugins.json"_s);
        FakeApi api;
        api.pages = QStringList(20, words(100));
        {
            Host host(&api, stateFile);
            host.load({QStringLiteral(LECTERN_PLUGINS_DIR)});
            host.emitEvent(u"page_changed"_s, {{u"page"_s, 4}});
            // Page 5 of 20: 16 pages of 100 words at the default 250 words a minute is 6.4 minutes.
            QCOMPARE(api.notifications, QStringList({u"About 7 minutes left in this document."_s}));
            QCOMPARE(api.textRequests, QList<PageIndex>({4}));

            host.emitEvent(u"page_changed"_s, {{u"page"_s, 5}});
            QCOMPARE(api.notifications.size(), 1); // Within the same minute.

            host.run(u"reading-time.set-speed"_s);
            QCOMPARE(api.notifications.last(), u"Reading speed: 300 words per minute."_s);
            QCOMPARE(pluginInfo(host, u"reading-time"_s).error, QString());
        }
        api.notifications.clear();
        Host host(&api, stateFile);
        host.load({QStringLiteral(LECTERN_PLUGINS_DIR)});
        host.emitEvent(u"page_changed"_s, {{u"page"_s, 4}});
        // The stored 300 words a minute: 1600 words is 5.3 minutes.
        QCOMPARE(api.notifications, QStringList({u"About 6 minutes left in this document."_s}));
    }
};

QTEST_GUILESS_MAIN(TestHost)
#include "tst_host.moc"
