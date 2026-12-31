// Opens a window before its interface exists and does things to it meanwhile: keys, clicks, a dropped file, closing and
// quitting. The input takes Qt's real path, which a headless Player can't check.
#include "Startup.h"
#include <QDropEvent>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMimeData>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QTimer>
#include <memory>
#ifdef Q_OS_MACOS
#include <qpa/qwindowsysteminterface.h>
constexpr bool waiting = true;
#else
constexpr bool waiting = false;
#endif

#define CHECK(test) do { if (!(test)) { qCritical() << "FAIL line" << __LINE__ << #test; return 1; } } while (false)
#define WAIT(test) CHECK(QTest::qWaitFor([&] { return bool(test); }, 5000))

namespace {
// Real input waits in Qt's queue until someone looks at the events. QTest's doesn't, and what does is in a header of
// Qt's own, which the Mac build has. Elsewhere the input arrives once the interface is complete.
void key(QWindow &window, int code, const QString &text) {
    for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease})
#ifdef Q_OS_MACOS
        QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::AsynchronousDelivery>(&window, type, code, {}, text);
#else
        qt_handleKeyEvent(&window, type, code, {}, text);
#endif
}
void click(QWindow &window) {
    static int time = 0;
    const QPointF at(20, 60), global = window.mapToGlobal(at);
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        const Qt::MouseButtons held = type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton;
#ifdef Q_OS_MACOS
        QWindowSystemInterface::handleMouseEvent<QWindowSystemInterface::AsynchronousDelivery>(&window, time += 1000, at, global, held, Qt::LeftButton, type);
#else
        qt_handleMouseEvent(&window, at, global, held, Qt::LeftButton, type, {}, time += 1000);
#endif
    }
}
bool drop(QWindow &window, const QList<QUrl> &files) {
    QMimeData data;
    data.setUrls(files);
    QDragEnterEvent enter(QPoint(20, 60), Qt::CopyAction, &data, Qt::LeftButton, {});
    QCoreApplication::sendEvent(&window, &enter);
    QDropEvent event(QPointF(20, 60), Qt::CopyAction, &data, Qt::LeftButton, {});
    QCoreApplication::sendEvent(&window, &event);
    return enter.isAccepted() && event.isAccepted();
}
// Runs while the interface is being built.
class Building : public QObject {
    Q_OBJECT
public:
    std::function<void()> during;
    Q_INVOKABLE void now() { if (during) during(); }
};
}

int main(int argc, char **argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app(argc, argv);
    QGuiApplication::setQuitOnLastWindowClosed(false);
    const auto yes = [] { return true; };
    const QUrl file = QUrl::fromLocalFile("/videos/a.mkv"), other = QUrl::fromLocalFile("/videos/b.mkv");

    {
        QQmlEngine engine;
        Building building;
        engine.rootContext()->setContextProperty("building", &building);
        QQmlComponent component(&engine);
        component.setData(R"(import QtQuick
            FocusScope {
                id: root
                focus: true
                property int clicks: 0
                property alias text: field.text
                MouseArea { anchors.fill: parent; onPressed: root.clicks++ }
                Item { Component.onCompleted: building.now() }
                TextInput { id: field; focus: true; width: 100; height: 20 }
            })", QUrl());
        QQuickWindow window;
        window.resize(400, 300);
        Startup startup(window);
        QList<QUrl> dropped;
        QObject::connect(&startup, &Startup::dropped, &app, [&](const QUrl &url) { dropped << url; });
        int shows = 0, frames = 0;
        QObject::connect(&window, &QQuickWindow::frameSwapped, &app, [&] {
            if (++frames > 1) return;
            if (waiting) key(window, Qt::Key_A, "a");
            click(window);
            if (!drop(window, {file})) qCritical("A file can't be dropped on the empty window");
            if (drop(window, {file, other})) qCritical("Two files can't open at once");
        });
        const auto show = [&] { ++shows; window.show(); window.requestActivate(); };
        // Everything arrives once while the window is empty, and once while the interface is being built. That doesn't
        // wait for what is still loading once the window has drawn.
        QElapsedTimer time;
        time.start();
        CHECK(startup.open(yes, show, [&] { return time.elapsed() > 3000; }));
        CHECK(time.elapsed() < 2000);
        CHECK(shows == 1 && window.isVisible() && frames > 0);
        CHECK(dropped == QList{file});
        building.during = [&] {
            if (waiting) key(window, Qt::Key_B, "b");
            click(window);
        };
        std::unique_ptr<QQuickItem> root(qobject_cast<QQuickItem *>(component.create()));
        CHECK(root);
        // Nothing has arrived yet, not even at what was already there.
        CHECK(root->property("text").toString().isEmpty());
        root->setParentItem(window.contentItem());
        root->setSize(window.size());
        const int before = frames;
        startup.handOver();
        key(window, Qt::Key_C, "c");
        WAIT(frames > before && root->property("text") == (waiting ? "abc" : "c"));
        // The clicks were for the empty window.
        CHECK(root->property("clicks") == 0);
        click(window);
        WAIT(root->property("clicks") == 1);
        // The interface takes files itself now.
        CHECK(!drop(window, {other}) && dropped.size() == 1);
    }

#ifdef Q_OS_MACOS
    // The close button waits like the keys, and closes the window as soon as someone looks.
    {
        QQuickWindow window;
        window.resize(400, 300);
        Startup startup(window);
        CHECK(startup.open(yes, [&] { window.show(); }, yes));
        QWindowSystemInterface::handleCloseEvent<QWindowSystemInterface::AsynchronousDelivery>(&window);
        CHECK(window.isVisible());
        startup.handOver();
        WAIT(!window.isVisible());
    }
#endif

    // Quitting and closing work while the window is still empty.
    for (const bool closing : {false, true}) {
        QQuickWindow window;
        window.resize(400, 300);
        Startup startup(window);
        QElapsedTimer time;
        time.start();
        CHECK(!startup.open(yes, [&] {
            window.show();
            window.blockSignals(true); // It doesn't say that it has drawn.
            QTimer::singleShot(20, &window, [&] {
                if (closing) window.close();
                // What the system sends when someone quits from the Dock or logs out.
                QEvent quit(QEvent::Quit);
                if (!closing) QCoreApplication::sendEvent(&app, &quit);
            });
        }, [] { return false; }));
        CHECK(time.elapsed() < 2000);
        CHECK(!window.isVisible());
        // Someone who quit a moment earlier isn't kept either. Then Player's own loop starts afresh.
        if (!closing) CHECK(!startup.open([] { return false; }, [] {}, [] { return false; }));
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
        QCoreApplication::exec();
    }

    // Someone can also quit before there is a window, so with the first events. Qt forgets that outside a loop.
    {
        QQuickWindow window;
        Startup startup(window);
        QCoreApplication::postEvent(&app, new QEvent(QEvent::Quit));
        CHECK(!startup.open(yes, [&] { window.show(); }, yes));
        CHECK(!window.isVisible());
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
        QCoreApplication::exec();
    }

    // Or just when the interface could be built.
    {
        QQuickWindow window;
        Startup startup(window);
        CHECK(!startup.open([] { return false; }, [] {}, [&] {
            QEvent quit(QEvent::Quit);
            return QCoreApplication::sendEvent(&app, &quit);
        }));
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
        QCoreApplication::exec();
    }

    // A start that turns out to be for a file shows no empty window, and the interface doesn't wait for one.
    {
        QQuickWindow window;
        Startup startup(window);
        int rounds = 0;
        CHECK(startup.open([] { return false; }, [&] { window.show(); }, [&] { return ++rounds > 3; }));
        CHECK(rounds > 3 && !window.isVisible());
    }

    // The theme can be known a little later than the window could show.
    {
        QQuickWindow window;
        Startup startup(window);
        bool themed = false;
        int shows = 0;
        QTimer::singleShot(20, &app, [&] { themed = true; });
        CHECK(startup.open([&] { return themed; }, [&] { ++shows; window.show(); }, [&] { return window.isVisible(); }));
        CHECK(shows == 1);
    }

    // A window that never draws doesn't keep the interface waiting, but it has as long as that takes to load.
    {
        QQuickWindow window;
        Startup startup(window);
        QElapsedTimer time;
        time.start();
        CHECK(startup.open(yes, [&] { window.show(); window.blockSignals(true); }, [&] { return time.elapsed() > 300; }));
        CHECK(time.elapsed() > 300 && time.elapsed() < 2000);
        window.blockSignals(false);
        CHECK(window.isVisible());
    }
    qInfo("PASS nothing reaches the interface before it is complete, and nothing gets lost");
    return 0;
}
#include "StartupTests.moc"
