// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/app.h"
#include "core/driver.h"
#include "core/offline.h"
#include "core/render_service.h"
#include "core/thumbnails.h"
#include "speech/speech.h"

#include <QCommandLineParser>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTextStream>

int main(int argc, char *argv[])
{
    // Ink strokes and other drawn shapes are plain triangles. Multisampling smooths their edges.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);

    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Lectern"));
    QCoreApplication::setApplicationVersion(QStringLiteral(LECTERN_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("lectern"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/lectern.svg")));

    for (const char *font : {":/fonts/inter/InterVariable.ttf", ":/fonts/phosphor/Phosphor.ttf",
                             ":/fonts/phosphor/Phosphor-Fill.ttf"}) {
        if (QFontDatabase::addApplicationFont(QString::fromLatin1(font)) < 0)
            qWarning("Could not load the bundled font %s", font);
    }
    QFont font(QStringLiteral("Inter Variable"));
    font.setPixelSize(13);
    QGuiApplication::setFont(font);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    // Small interface text is sharpest when the font engine hints it to the pixel grid.
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("A fast PDF reader for deep reading."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("files"), QStringLiteral("PDF files to open."), QStringLiteral("[files...]"));
    // For the project's own interface tests. See tests/ui/README.md.
    const QCommandLineOption drive(QStringLiteral("drive"), QStringLiteral("Run a scenario file against the app, then exit."),
                                   QStringLiteral("scenario.qml"));
    const QCommandLineOption out(QStringLiteral("out"), QStringLiteral("Folder for a scenario's screenshots."),
                                 QStringLiteral("folder"), QStringLiteral("."));
    const QCommandLineOption speechCheck(QStringLiteral("speech-check"),
                                         QStringLiteral("Say which speech engine reading aloud would use, then exit."));
    parser.addOption(drive);
    parser.addOption(out);
    parser.addOption(speechCheck);
    parser.process(app);

    if (parser.isSet(speechCheck)) {
        // Status 0 with a working voice, 1 without. Never the silent test engine.
        const auto engine = lectern::speech::createSystemEngine();
        QTextStream stream(stdout);
        if (engine->isAvailable()) {
            stream << "speech: " << engine->name() << ", " << engine->voices().size() << " voices\n";
            return 0;
        }
        stream << "speech: none. Install speech-dispatcher with a voice such as espeak-ng, or install flite.\n";
        return 1;
    }

    lectern::App::instance()->setStartupFiles(parser.positionalArguments());
    if (parser.isSet(drive))
        lectern::Driver::instance()->configure(parser.value(drive), parser.value(out));

    // Created here, on the main thread, before any image loader thread asks for it.
    lectern::RenderService::instance();

    int status = 0;
    {
        // Declared before the engine, which uses it until it is gone.
        lectern::OfflineNetwork offline;
        QQmlApplicationEngine engine;
        engine.setNetworkAccessManagerFactory(&offline);
        engine.addImageProvider(QStringLiteral("thumbnails"), new lectern::ThumbnailProvider);
        QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                         [] { QCoreApplication::exit(101); }, Qt::QueuedConnection);
        engine.loadFromModule("Lectern", "Main");
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0)))
            lectern::Driver::instance()->setWindow(window);
        status = app.exec();
    }
    // After the interface, before the application object: the library closes its database here.
    lectern::App::shutdown();
    return status;
}
