// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/driver.h"

#include "core/offline.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QKeySequence>
#include <QNativeGestureEvent>
#include <QPointingDevice>
#include <QProcess>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTcpServer>
#include <QTcpSocket>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

// Qt's own entry points for synthetic input. They feed the window system interface, so shortcuts,
// hover and grabs behave as they do for a person's input.
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *window, const QPointF &local, const QPointF &global,
                                      Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type,
                                      Qt::KeyboardModifiers mods, int timestamp);
Q_GUI_EXPORT void qt_handleKeyEvent(QWindow *window, QEvent::Type type, int key, Qt::KeyboardModifiers mods,
                                    const QString &text, bool autorep, ushort count);
Q_GUI_EXPORT void qt_handleWheelEvent(QWindow *window, const QPointF &local, const QPointF &global,
                                      QPoint pixelDelta, QPoint angleDelta, Qt::KeyboardModifiers mods,
                                      Qt::ScrollPhase phase);

namespace lectern {

namespace {

bool shown(const QQuickItem *item)
{
    return item->isVisible() && item->width() > 0 && item->height() > 0;
}

// Depth first in drawing order, so the first match is the one a reader sees first.
template <typename Visit>
bool walk(QQuickItem *item, const Visit &visit)
{
    if (!item->isVisible())
        return false;
    if (visit(item))
        return true;
    const auto children = item->childItems();
    for (QQuickItem *child : children) {
        if (walk(child, visit))
            return true;
    }
    return false;
}

bool isType(const QQuickItem *item, const QString &typeName)
{
    for (const QMetaObject *meta = item->metaObject(); meta; meta = meta->superClass()) {
        const QString name = QString::fromLatin1(meta->className());
        // "lectern::PdfView", "IconButton_QMLTYPE_12", "Button_QML_3".
        const QString bare = name.section(QStringLiteral("::"), -1).section(QStringLiteral("_QML"), 0, 0);
        if (bare == typeName)
            return true;
    }
    return false;
}

int timestamp()
{
    static int time = 1000;
    return time += 16;
}

} // namespace

Driver *Driver::instance()
{
    static Driver *driver = new Driver(qApp);
    return driver;
}

Driver *Driver::create(QQmlEngine *, QJSEngine *)
{
    QQmlEngine::setObjectOwnership(instance(), QQmlEngine::CppOwnership);
    return instance();
}

void Driver::configure(const QString &scenarioFile, const QString &outputDirectory)
{
    m_scenario = QUrl::fromLocalFile(QFileInfo(scenarioFile).absoluteFilePath());
    m_output = QDir(outputDirectory).absolutePath();
    QDir().mkpath(m_output);
}

QQuickItem *Driver::find(const QString &objectName) const
{
    QQuickItem *found = nullptr;
    if (m_window)
        walk(m_window->contentItem(), [&](QQuickItem *item) {
            if (item->objectName() != objectName || !shown(item))
                return false;
            found = item;
            return true;
        });
    return found;
}

QVariantList Driver::findAll(const QString &objectName) const
{
    QVariantList found;
    if (m_window)
        walk(m_window->contentItem(), [&](QQuickItem *item) {
            if (item->objectName() == objectName && shown(item))
                found.append(QVariant::fromValue(item));
            return false;
        });
    return found;
}

QQuickItem *Driver::findType(const QString &typeName, QQuickItem *root) const
{
    QQuickItem *found = nullptr;
    QQuickItem *start = root ? root : (m_window ? m_window->contentItem() : nullptr);
    if (start)
        walk(start, [&](QQuickItem *item) {
            if (!shown(item) || !isType(item, typeName))
                return false;
            found = item;
            return true;
        });
    return found;
}

QVariantList Driver::findAllType(const QString &typeName, QQuickItem *root) const
{
    QVariantList found;
    QQuickItem *start = root ? root : (m_window ? m_window->contentItem() : nullptr);
    if (start)
        walk(start, [&](QQuickItem *item) {
            if (shown(item) && isType(item, typeName))
                found.append(QVariant::fromValue(item));
            return false;
        });
    return found;
}

QPointF Driver::center(QQuickItem *item) const
{
    return item ? item->mapToScene(QPointF(item->width() / 2, item->height() / 2)) : QPointF(-1, -1);
}

QPointF Driver::at(QQuickItem *item, double x, double y) const
{
    return item ? item->mapToScene(QPointF(x, y)) : QPointF(-1, -1);
}

void Driver::mouse(int type, double x, double y, int button, int buttons, int modifiers)
{
    if (!m_window)
        return;
    const QPointF local(x, y);
    qt_handleMouseEvent(m_window, local, m_window->mapToGlobal(local), Qt::MouseButtons(buttons),
                        Qt::MouseButton(button), QEvent::Type(type), Qt::KeyboardModifiers(modifiers), timestamp());
    QCoreApplication::processEvents();
}

void Driver::press(double x, double y, int button, int modifiers)
{
    m_buttons |= button;
    mouse(QEvent::MouseButtonPress, x, y, button, m_buttons, modifiers);
}

void Driver::move(double x, double y)
{
    mouse(QEvent::MouseMove, x, y, Qt::NoButton, m_buttons, Qt::NoModifier);
}

void Driver::release(double x, double y, int button, int modifiers)
{
    m_buttons &= ~button;
    mouse(QEvent::MouseButtonRelease, x, y, button, m_buttons, modifiers);
}

void Driver::click(double x, double y, int button, int modifiers)
{
    move(x, y);
    press(x, y, button, modifiers);
    release(x, y, button, modifiers);
}

bool Driver::clickItem(QQuickItem *item)
{
    if (!item || !shown(item)) {
        check(false, QStringLiteral("clickItem: the item is missing or hidden"));
        return false;
    }
    const QPointF point = center(item);
    click(point.x(), point.y());
    return true;
}

bool Driver::clickName(const QString &objectName)
{
    QQuickItem *item = find(objectName);
    if (!item) {
        check(false, QStringLiteral("clickName: nothing visible is named \"%1\"").arg(objectName));
        return false;
    }
    return clickItem(item);
}

void Driver::doubleClick(double x, double y)
{
    // Two presses close together in time and place: Qt turns the second into a double click.
    click(x, y);
    press(x, y);
    release(x, y);
}

void Driver::drag(double x1, double y1, double x2, double y2, int steps)
{
    move(x1, y1);
    press(x1, y1);
    steps = std::max(steps, 2);
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / steps;
        move(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t);
    }
    release(x2, y2);
}

void Driver::wheel(double x, double y, double notches, int modifiers)
{
    if (!m_window)
        return;
    const QPointF local(x, y);
    qt_handleWheelEvent(m_window, local, m_window->mapToGlobal(local), QPoint(), QPoint(0, qRound(notches * 120)),
                        Qt::KeyboardModifiers(modifiers), Qt::NoScrollPhase);
    QCoreApplication::processEvents();
}

void Driver::swipe(double x, double y, double dx, double dy, int milliseconds)
{
    if (!m_window || m_swipeLeft > 0)
        return;
    constexpr int kInterval = 8; // A touchpad reports about 125 times a second.
    m_swipeLeft = std::max(2, milliseconds / kInterval);
    m_swipeAt = QPointF(x, y);
    m_swipeStep = QPointF(dx, dy) / m_swipeLeft;
    m_swipeCarry = QPointF();
    m_swipeBegun = false;
    m_swipeTimer.setTimerType(Qt::PreciseTimer);
    m_swipeTimer.setInterval(kInterval);
    m_swipeTimer.callOnTimeout(this, &Driver::swipeStep, Qt::UniqueConnection);
    m_swipeTimer.start();
}

void Driver::swipeStep()
{
    if (!m_window || m_swipeLeft <= 0) {
        m_swipeTimer.stop();
        m_swipeLeft = 0;
        return;
    }
    // Sending an event can run the event loop, and this timer with it. The state is settled
    // before anything is sent, so a nested step neither repeats an event nor ends the swipe twice.
    const bool last = --m_swipeLeft == 0;
    if (last)
        m_swipeTimer.stop();
    const Qt::ScrollPhase phase = m_swipeBegun ? Qt::ScrollUpdate : Qt::ScrollBegin;
    m_swipeBegun = true;
    // Whole pixels go out. The fraction left over joins the next event.
    const QPointF wanted = m_swipeStep + m_swipeCarry;
    const QPoint pixels(int(std::trunc(wanted.x())), int(std::trunc(wanted.y())));
    m_swipeCarry = wanted - QPointF(pixels);
    const QPointF at = m_swipeAt;
    const QPointF global = m_window->mapToGlobal(at);
    qt_handleWheelEvent(m_window, at, global, pixels, pixels, Qt::NoModifier, phase);
    if (last && m_window)
        qt_handleWheelEvent(m_window, at, global, QPoint(), QPoint(), Qt::NoModifier, Qt::ScrollEnd);
}

void Driver::pinch(double x, double y, double factor, int steps)
{
    if (!m_window || factor <= 0.0)
        return;
    steps = std::max(steps, 1);
    const QPointF local(x, y);
    const QPointF global = m_window->mapToGlobal(local);
    const QPointingDevice *device = QPointingDevice::primaryPointingDevice();
    // Each event carries the change since the last one: the same ratio every time.
    const double change = std::pow(factor, 1.0 / steps) - 1.0;
    auto send = [&](Qt::NativeGestureType type, double value) {
        QNativeGestureEvent event(type, device, 2, local, local, global, value, QPointF(), 1);
        QCoreApplication::sendEvent(m_window, &event);
    };
    send(Qt::BeginNativeGesture, 0.0);
    for (int i = 0; i < steps; ++i)
        send(Qt::ZoomNativeGesture, change);
    send(Qt::EndNativeGesture, 0.0);
    QCoreApplication::processEvents();
}

void Driver::key(const QString &sequence)
{
    if (!m_window)
        return;
    const QKeySequence parsed(sequence);
    if (parsed.isEmpty()) {
        check(false, QStringLiteral("key: \"%1\" is not a key").arg(sequence));
        return;
    }
    const QKeyCombination combination = parsed[0];
    const int key = combination.key();
    const Qt::KeyboardModifiers modifiers = combination.keyboardModifiers();
    QString text;
    if (!(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        if (key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde) {
            text = QString(QChar(key));
            if (!(modifiers & Qt::ShiftModifier))
                text = text.toLower();
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            text = QStringLiteral("\r");
        }
    }
    qt_handleKeyEvent(m_window, QEvent::KeyPress, key, modifiers, text, false, 1);
    qt_handleKeyEvent(m_window, QEvent::KeyRelease, key, modifiers, text, false, 1);
    QCoreApplication::processEvents();
}

void Driver::type(const QString &text)
{
    if (!m_window)
        return;
    for (const QChar c : text) {
        const QChar upper = c.toUpper();
        const int key = upper.unicode() < 0x80 ? int(upper.unicode()) : int(Qt::Key_unknown);
        const Qt::KeyboardModifiers modifiers = c.isUpper() ? Qt::ShiftModifier : Qt::NoModifier;
        qt_handleKeyEvent(m_window, QEvent::KeyPress, key, modifiers, QString(c), false, 1);
        qt_handleKeyEvent(m_window, QEvent::KeyRelease, key, modifiers, QString(c), false, 1);
    }
    QCoreApplication::processEvents();
}

QImage Driver::grab()
{
    return m_window ? m_window->grabWindow() : QImage();
}

bool Driver::shot(const QString &name)
{
    const QImage image = grab();
    const QString path = outputPath(name.endsWith(QLatin1String(".png")) ? name : name + QStringLiteral(".png"));
    const bool saved = !image.isNull() && image.save(path);
    if (!saved)
        check(false, QStringLiteral("shot: could not save %1").arg(path));
    return saved;
}

QColor Driver::pixel(double x, double y)
{
    const QImage image = grab();
    const double ratio = image.devicePixelRatio();
    const QPoint point(qRound(x * ratio), qRound(y * ratio));
    return image.rect().contains(point) ? image.pixelColor(point) : QColor();
}

double Driver::lightness(double x, double y, double width, double height)
{
    const QImage image = grab();
    const double ratio = image.devicePixelRatio();
    const QRect area = QRectF(x * ratio, y * ratio, width * ratio, height * ratio).toRect().intersected(image.rect());
    if (area.isEmpty())
        return -1;
    double sum = 0;
    for (int row = area.top(); row <= area.bottom(); ++row) {
        for (int column = area.left(); column <= area.right(); ++column)
            sum += image.pixelColor(column, row).lightnessF();
    }
    return sum / (double(area.width()) * area.height());
}

int Driver::countColor(double x, double y, double width, double height, const QColor &color, int tolerance)
{
    const QImage image = grab();
    const double ratio = image.devicePixelRatio();
    const QRect area = QRectF(x * ratio, y * ratio, width * ratio, height * ratio).toRect().intersected(image.rect());
    int count = 0;
    for (int row = area.top(); row <= area.bottom(); ++row) {
        for (int column = area.left(); column <= area.right(); ++column) {
            const QColor c = image.pixelColor(column, row);
            if (std::abs(c.red() - color.red()) <= tolerance && std::abs(c.green() - color.green()) <= tolerance
                && std::abs(c.blue() - color.blue()) <= tolerance)
                ++count;
        }
    }
    return count;
}

void Driver::startFrameLog()
{
    if (!m_window)
        return;
    if (!m_frameLogConnected) {
        m_frameLogConnected = true;
        connect(m_window, &QQuickWindow::frameSwapped, this, [this] {
            if (m_frameClock.isValid())
                m_frameGaps.append(m_frameClock.nsecsElapsed() / 1e6);
            m_frameClock.start();
        });
    }
    m_frameGaps.clear();
    m_frameClock.invalidate();
}

QVariantMap Driver::frameStats() const
{
    QVector<double> sorted = m_frameGaps;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0;
    for (double gap : sorted)
        sum += gap;
    const auto at = [&](double share) { return sorted.isEmpty() ? 0.0 : sorted.at(qsizetype((sorted.size() - 1) * share)); };
    return {{QStringLiteral("frames"), int(sorted.size())},
            {QStringLiteral("average"), sorted.isEmpty() ? 0.0 : sum / sorted.size()},
            {QStringLiteral("p95"), at(0.95)},
            {QStringLiteral("max"), at(1.0)}};
}

void Driver::check(bool ok, const QString &what)
{
    ++m_checks;
    if (!ok)
        ++m_failures;
    std::fprintf(stdout, "%s %s\n", ok ? "PASS" : "FAIL", qPrintable(what));
    std::fflush(stdout);
}

void Driver::note(const QString &text)
{
    std::fprintf(stdout, "NOTE %s\n", qPrintable(text));
    std::fflush(stdout);
}

QString Driver::fixture(const QString &name) const
{
    // A packaged build is driven on another machine than the one that built it, where the
    // source is somewhere else.
    return qEnvironmentVariable("LECTERN_SOURCE_DIR", QStringLiteral(LECTERN_SOURCE_DIR)) + QStringLiteral("/tests/fixtures/") + name;
}

QString Driver::copyOfFixture(const QString &name, const QString &as)
{
    const QString target = outputPath(as.isEmpty() ? QFileInfo(name).fileName() : as);
    QFile::remove(target);
    if (!QFile::copy(fixture(name), target))
        check(false, QStringLiteral("copyOfFixture: could not copy %1").arg(name));
    QFile::setPermissions(target, QFile::ReadOwner | QFile::WriteOwner);
    return target;
}

QString Driver::outputPath(const QString &name) const
{
    return m_output + QLatin1Char('/') + name;
}

bool Driver::fileExists(const QString &path) const
{
    return QFileInfo::exists(path);
}

QString Driver::readFile(const QString &path) const
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QString Driver::run(const QString &program, const QStringList &arguments) const
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForFinished(20000))
        return {};
    return QString::fromUtf8(process.readAllStandardOutput());
}

int Driver::listen()
{
    if (!m_listener) {
        m_listener = new QTcpServer(this);
        connect(m_listener, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_listener->nextPendingConnection()) {
                ++m_heard;
                socket->disconnectFromHost();
                socket->deleteLater();
            }
        });
        m_listener->listen(QHostAddress::LocalHost);
    }
    return m_listener->serverPort();
}

int Driver::refused() const
{
    return OfflineNetwork::refused();
}

void Driver::finish()
{
    std::fprintf(stdout, "DONE %d checks, %d failed\n", m_checks, m_failures);
    std::fflush(stdout);
    // LECTERN_DRIVE_END=kill ends the run as a crash or a kill would: nothing gets to save on the
    // way out, so only what the app saved along the way is on disk.
    if (qEnvironmentVariable("LECTERN_DRIVE_END") == u"kill")
        std::_Exit(std::min(m_failures, 100));
    QCoreApplication::exit(std::min(m_failures, 100));
}

} // namespace lectern
