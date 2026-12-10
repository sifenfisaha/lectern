// SPDX-License-Identifier: GPL-3.0-or-later
// Scripted runs of the real app: a scenario file clicks, types and takes screenshots through
// the same event path as a person's input, then reports what held. Started with --drive.
#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;
class QQuickItem;
class QQuickWindow;
class QTcpServer;

namespace lectern {

class Driver : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    /// The scenario to run, or empty in a normal run.
    Q_PROPERTY(QUrl scenario READ scenario CONSTANT)
    Q_PROPERTY(bool active READ isActive CONSTANT)

public:
    static Driver *instance();
    static Driver *create(QQmlEngine *, QJSEngine *);

    void configure(const QString &scenarioFile, const QString &outputDirectory);
    void setWindow(QQuickWindow *window) { m_window = window; }
    QUrl scenario() const { return m_scenario; }
    bool isActive() const { return !m_scenario.isEmpty(); }
    int failures() const { return m_failures; }

    /// The first visible item with this objectName, or null.
    Q_INVOKABLE QQuickItem *find(const QString &objectName) const;
    /// Every visible item with this objectName, in drawing order.
    Q_INVOKABLE QVariantList findAll(const QString &objectName) const;
    /// The first visible item of a QML type or C++ class ("PdfView") under `root` (or the window).
    Q_INVOKABLE QQuickItem *findType(const QString &typeName, QQuickItem *root = nullptr) const;
    /// Every visible item of that type under `root` (or the window), in drawing order.
    Q_INVOKABLE QVariantList findAllType(const QString &typeName, QQuickItem *root = nullptr) const;
    /// The middle of an item, in window coordinates.
    Q_INVOKABLE QPointF center(QQuickItem *item) const;
    /// A point of an item in window coordinates.
    Q_INVOKABLE QPointF at(QQuickItem *item, double x, double y) const;

    Q_INVOKABLE void click(double x, double y, int button = Qt::LeftButton, int modifiers = Qt::NoModifier);
    /// Clicks the middle of an item. Records a failure when the item is null or hidden.
    Q_INVOKABLE bool clickItem(QQuickItem *item);
    /// Clicks the first visible item with this objectName.
    Q_INVOKABLE bool clickName(const QString &objectName);
    Q_INVOKABLE void doubleClick(double x, double y);
    Q_INVOKABLE void press(double x, double y, int button = Qt::LeftButton, int modifiers = Qt::NoModifier);
    Q_INVOKABLE void move(double x, double y);
    Q_INVOKABLE void release(double x, double y, int button = Qt::LeftButton, int modifiers = Qt::NoModifier);
    /// Presses at the first point, moves in steps to the second and releases there.
    Q_INVOKABLE void drag(double x1, double y1, double x2, double y2, int steps = 12);
    /// One wheel event. `notches` > 0 scrolls up, as a mouse wheel does.
    Q_INVOKABLE void wheel(double x, double y, double notches, int modifiers = Qt::NoModifier);
    /// Two fingers on a touchpad move by (dx, dy) pixels over `milliseconds`, then lift. The
    /// content follows the fingers, so a negative dy scrolls forward. Events go out at the rate
    /// of a touchpad, about 125 a second, while the event loop runs: `swiping` stays true until
    /// the fingers have lifted. Lifting at speed leaves a view coasting.
    Q_INVOKABLE void swipe(double x, double y, double dx, double dy, int milliseconds);
    Q_INVOKABLE bool swiping() const { return m_swipeLeft > 0; }
    /// Two fingers on a touchpad pinch at (x, y) until the content is `factor` times its size,
    /// in `steps` events sent at once.
    Q_INVOKABLE void pinch(double x, double y, double factor, int steps = 12);
    /// A key press and release, written as a shortcut: "Ctrl+F", "Escape", "Shift+Right".
    Q_INVOKABLE void key(const QString &sequence);
    Q_INVOKABLE void type(const QString &text);

    /// Saves the window as <output>/<name>.png.
    Q_INVOKABLE bool shot(const QString &name);
    /// The colour of a window pixel.
    Q_INVOKABLE QColor pixel(double x, double y);
    /// The mean lightness (0 to 1) of a window area.
    Q_INVOKABLE double lightness(double x, double y, double width, double height);
    /// How many pixels of a window area are close to a colour.
    Q_INVOKABLE int countColor(double x, double y, double width, double height, const QColor &color, int tolerance = 40);

    /// Starts timing frames. frameStats() then reports the frames drawn since: their count and
    /// the average, 95th percentile and longest time between two frames, in milliseconds.
    Q_INVOKABLE void startFrameLog();
    Q_INVOKABLE QVariantMap frameStats() const;

    /// Records one result line: PASS or FAIL with what was checked.
    Q_INVOKABLE void check(bool ok, const QString &what);
    Q_INVOKABLE void note(const QString &text);
    /// The path of a file under tests/fixtures.
    Q_INVOKABLE QString fixture(const QString &name) const;
    /// A fresh copy of a fixture in the output directory, for scenarios that change the file.
    Q_INVOKABLE QString copyOfFixture(const QString &name, const QString &as = {});
    Q_INVOKABLE QString outputPath(const QString &name) const;
    Q_INVOKABLE bool fileExists(const QString &path) const;
    Q_INVOKABLE QString readFile(const QString &path) const;
    /// Runs a program and returns its standard output. For checks with outside tools (pdftotext).
    Q_INVOKABLE QString run(const QString &program, const QStringList &arguments) const;
    /// Starts listening on a free port of this machine and returns the port. With heard(), a
    /// scenario shows that nothing in the app connected to an address it was handed.
    Q_INVOKABLE int listen();
    /// Connections made to the listen() port so far.
    Q_INVOKABLE int heard() const { return m_heard; }
    /// Network requests the interface made and Lectern refused, since the start.
    Q_INVOKABLE int refused() const;
    /// Ends the run. The process exits with the number of failed checks.
    Q_INVOKABLE void finish();

private:
    // Private, so QML takes the one instance from create() and cannot build its own.
    explicit Driver(QObject *parent = nullptr) : QObject(parent) {}
    QImage grab();
    void mouse(int type, double x, double y, int button, int buttons, int modifiers);

    QQuickWindow *m_window = nullptr;
    QUrl m_scenario;
    QString m_output;
    int m_checks = 0;
    int m_failures = 0;
    int m_buttons = 0;
    QTcpServer *m_listener = nullptr;
    int m_heard = 0;
    // A swipe in progress: what is left to send, and the fraction of a pixel carried over.
    QTimer m_swipeTimer;
    QPointF m_swipeAt;
    QPointF m_swipeStep;
    QPointF m_swipeCarry;
    int m_swipeLeft = 0;
    bool m_swipeBegun = false;
    void swipeStep();
    QVector<double> m_frameGaps; ///< Milliseconds between consecutive frames since startFrameLog().
    QElapsedTimer m_frameClock;
    bool m_frameLogConnected = false;
};

} // namespace lectern
