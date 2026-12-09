// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugins/host.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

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
            coroutine.wrap(function() coroutine.yield("co") end)(),
            type(os.time()), type(os.clock()), os.date("!%Y", 0),
            tostring(io), tostring(debug), tostring(package), tostring(os.execute), tostring(os.getenv),
          }
          lectern.notify(table.concat(parts, " "))
        )"));
        FakeApi api;
        Host host(&api);
        host.load({root.path()});
        host.run(u"probe.run"_s);
        QCOMPARE(pluginInfo(host, u"probe"_s).error, QString());
        QCOMPARE(api.notifications, QStringList({u"007 a+b 9 é co number number 1970 nil nil nil nil nil"_s}));
    }

    void runawayScriptsAreStopped_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::newRow("loop") << QByteArray("while true do end");
        QTest::newRow("loop that catches its errors")
            << QByteArray("while true do pcall(function() while true do end end) end");
        QTest::newRow("loop in a coroutine")
            << QByteArray("coroutine.resume(coroutine.create(function() while true do end end))");
        QTest::newRow("endless tail calls") << QByteArray("local function f() return f() end\nreturn f()");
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
    }

    void runawayLoadIsStopped()
    {
        QTemporaryDir root;
        writePlugin(root, u"spinner"_s, "while true do end\nreturn {}");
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
        QTest::newRow("growing table") << QByteArray("local t = {} while true do t[#t + 1] = string.rep('x', 1 << 20) .. #t end");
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
        QVERIFY2(message.contains(error), qPrintable(message));
        QVERIFY2(!message.contains(u'\n'), qPrintable(message));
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
