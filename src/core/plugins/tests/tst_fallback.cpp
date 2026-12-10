// SPDX-License-Identifier: GPL-3.0-or-later
// A program of its own, because the timer's signal is claimed once per process: here another
// part of the program holds that signal before the first plugin runs.
#include "plugins/host.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <csignal>

using namespace lectern;
using namespace lectern::plugins;
using namespace Qt::StringLiterals;

namespace {

class NoApi : public HostApi {
public:
    QStringList notifications;

    QString documentPath() const override { return {}; }
    QString documentTitle() const override { return {}; }
    int pageCount() const override { return 0; }
    PageIndex currentPage() const override { return -1; }
    QString pageText(PageIndex) const override { return {}; }
    QString selectedText() const override { return {}; }
    QVector<MarkedText> annotations() const override { return {}; }
    void goToPage(PageIndex) override {}
    void notify(const QString &message) override { notifications.append(message); }
    void setClipboard(const QString &) override {}
    void showPanel(const QString &, const QString &) override {}
    void saveText(const QString &, const QString &) override {}
};

std::atomic<int> g_foreignSignals = 0;

void foreignHandler(int)
{
    ++g_foreignSignals;
}

void writePlugin(const QTemporaryDir &root, const QString &id, const QByteArray &source)
{
    QDir().mkpath(root.filePath(id));
    QFile file(root.filePath(id + u"/plugin.lua"_s));
    if (!file.open(QIODevice::WriteOnly) || file.write(source) != source.size())
        qFatal("cannot write the plugin %s", qPrintable(id));
}

} // namespace

class TestFallback : public QObject {
    Q_OBJECT

private slots:
    void aTakenSignalLeavesTheHooksAndSaysSo()
    {
#ifndef Q_OS_LINUX
        QSKIP("The timer exists on Linux only.");
#else
        const int signal = SIGRTMIN + 6;
        struct sigaction foreign {};
        foreign.sa_handler = foreignHandler;
        sigemptyset(&foreign.sa_mask);
        QCOMPARE(sigaction(signal, &foreign, nullptr), 0);

        QTemporaryDir root;
        writePlugin(root, u"spinner"_s, "return { commands = { { id = 'run', run = function() while true do end end } } }");
        writePlugin(root, u"good"_s, "return { commands = { { id = 'ping', run = function() lectern.notify('pong') end } } }");
        NoApi api;
        Host host(&api);

        // Said once, however many plugins load and run.
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"^Plugins: no timer ends a call at the time limit.*signal"_s));
        QTest::failOnWarning(QRegularExpression(u"no timer"_s));
        host.load({root.path()});

        QElapsedTimer timer;
        timer.start();
        host.run(u"spinner.run"_s);
        const qint64 elapsed = timer.elapsed();
        host.run(u"good.ping"_s);

        // The instruction count still ends a plain loop.
        QVERIFY2(elapsed < 1000, qPrintable(u"took %1 ms"_s.arg(elapsed)));
        QCOMPARE(api.notifications, QStringList({u"pong"_s}));
        for (const PluginInfo &info : host.plugins())
            QCOMPARE(info.stop, info.id == u"spinner"_s ? Stop::RanTooLong : Stop::None);

        // The other owner keeps its handler, and no timer of Lectern's fired into it.
        struct sigaction now {};
        QCOMPARE(sigaction(signal, nullptr, &now), 0);
        QVERIFY(now.sa_handler == foreignHandler);
        QCOMPARE(g_foreignSignals.load(), 0);
#endif
    }
};

QTEST_GUILESS_MAIN(TestFallback)
#include "tst_fallback.moc"
