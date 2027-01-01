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
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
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
// Qt draws in a thread of its own with most graphics cards on Windows and Linux.
const bool threaded = qgetenv("QSG_RENDER_LOOP") == "threaded";
// Without a graphics card, that thread can miss that its window goes away while the picture still moves, and Qt then
// waits for it forever. It doesn't miss that once it rests.
struct Window : QQuickWindow {
    ~Window() override {
        hide();
        if (threaded) QTest::qWait(100);
    }
};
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
        Window window;
        window.resize(400, 300);
        Startup startup(window, {});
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
        startup.handOver(nullptr);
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
        Window window;
        window.resize(400, 300);
        Startup startup(window, {});
        CHECK(startup.open(yes, [&] { window.show(); }, yes));
        QWindowSystemInterface::handleCloseEvent<QWindowSystemInterface::AsynchronousDelivery>(&window);
        CHECK(window.isVisible());
        startup.handOver(nullptr);
        WAIT(!window.isVisible());
    }
#endif

    // Quitting and closing work while the window is still empty.
    for (const bool closing : {false, true}) {
        Window window;
        window.resize(400, 300);
        Startup startup(window, {});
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
        Window window;
        Startup startup(window, {});
        QCoreApplication::postEvent(&app, new QEvent(QEvent::Quit));
        CHECK(!startup.open(yes, [&] { window.show(); }, yes));
        CHECK(!window.isVisible());
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
        QCoreApplication::exec();
    }

    // Or just when the interface could be built.
    {
        Window window;
        Startup startup(window, {});
        CHECK(!startup.open([] { return false; }, [] {}, [&] {
            QEvent quit(QEvent::Quit);
            return QCoreApplication::sendEvent(&app, &quit);
        }));
        QTimer::singleShot(0, &app, &QCoreApplication::quit);
        QCoreApplication::exec();
    }

    // A start that turns out to be for a file shows no empty window, and the interface doesn't wait for one.
    {
        Window window;
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick; Item { signal finished() }", QUrl());
        const QPointer<QQuickItem> screen(qobject_cast<QQuickItem *>(component.create()));
        CHECK(screen);
        Startup startup(window, std::unique_ptr<QQuickItem>(screen));
        int rounds = 0;
        CHECK(startup.open([] { return false; }, [&] { window.show(); }, [&] { return ++rounds > 3; }));
        CHECK(rounds > 3 && !window.isVisible() && !screen);
    }

    // The theme can be known a little later than the window could show.
    {
        Window window;
        Startup startup(window, {});
        bool themed = false;
        int shows = 0;
        QTimer::singleShot(20, &app, [&] { themed = true; });
        CHECK(startup.open([&] { return themed; }, [&] { ++shows; window.show(); }, [&] { return window.isVisible(); }));
        CHECK(shows == 1);
    }

    // A window that never draws doesn't keep the interface waiting, but it has as long as that takes to load.
    {
        Window window;
        Startup startup(window, {});
        QElapsedTimer time;
        time.start();
        CHECK(startup.open(yes, [&] { window.show(); window.blockSignals(true); }, [&] { return time.elapsed() > 300; }));
        CHECK(time.elapsed() > 300 && time.elapsed() < 2000);
        window.blockSignals(false);
        CHECK(window.isVisible());
    }
    qInfo("PASS nothing reaches the interface before it is complete, and nothing gets lost");

    // The start screen itself, over something that stands in for History.
    qmlRegisterType<QTimer>("PlayerNative", 1, 0, "ClockTimer");
    const QColor background("#1b1b1d"), accent("#e00000");
    struct Start {
        QQmlEngine engine;
        QQmlPropertyMap ui, model;
        Window window;
        QPointer<QQuickItem> screen;
        std::unique_ptr<Startup> startup;
        std::unique_ptr<QQuickItem> root;
        QList<qreal> ways;
        QElapsedTimer time;
        // Pictures that Qt has drawn while this thread stood still, right after the window has opened.
        std::optional<int> alone;
        QQuickItem *history() const { return root->findChild<QQuickItem *>("history"); }
    };
    // Shows the start screen as Player does, and builds the interface under it.
    const auto begin = [&](Start &start, bool reading, bool reduced, int bar = 0) {
        start.engine.addImageProvider("mark", new StartMark);
        start.ui.insert({{"background", background}, {"accent", accent}, {"track", QColor("#444444")}});
        start.model.insert({{"reading", reading ? 1 : 0}, {"usable", false}});
        start.engine.rootContext()->setContextProperty("ui", &start.ui);
        start.engine.rootContext()->setContextProperty("historyModel", &start.model);
        QQmlComponent component(&start.engine, QUrl("qrc:/StartScreen.qml"));
        std::unique_ptr<QQuickItem> screen(qobject_cast<QQuickItem *>(component.create()));
        if (!screen) { qCritical().noquote() << component.errorString(); return false; }
        start.screen = screen.get();
        screen->setProperty("reducedMotion", reduced);
        start.window.resize(400, 300);
        start.window.setColor(background);
        start.startup = std::make_unique<Startup>(start.window, std::move(screen));
        start.time.start();
        if (!start.startup->open(yes, [&] { start.window.show(); start.window.requestActivate(); }, yes)) return false;
        if (start.alone) {
            std::atomic_int pictures = 0;
            const auto count = QObject::connect(&start.window, &QQuickWindow::frameSwapped, &start.window, [&] { ++pictures; }, Qt::DirectConnection);
            QThread::msleep(300);
            QObject::disconnect(count);
            start.alone = pictures;
        }
        QQmlComponent interface(&start.engine);
        interface.setData(R"(import QtQuick
            FocusScope {
                id: root
                focus: true
                property int clicks: 0
                property alias text: field.text
                Rectangle {
                    objectName: "history"
                    property alias logo: brand
                    property bool arriving: false
                    property real rise: 0
                    anchors.fill: parent; color: "green"
                    Rectangle { id: brand; x: 16; y: 19; width: 23; height: 18 }
                    MouseArea { anchors.fill: parent; onPressed: root.clicks++ }
                    TextInput { id: field; focus: true; y: 100; width: 100; height: 20 }
                }
            })", QUrl());
        start.root.reset(qobject_cast<QQuickItem *>(interface.create()));
        if (!start.root) { qCritical().noquote() << interface.errorString(); return false; }
        start.root->setParentItem(start.window.contentItem());
        start.root->setY(bar);
        start.root->setSize(QSizeF(start.window.width(), start.window.height() - bar));
        auto *logo = start.screen->findChild<QQuickItem *>("startLogo");
        QObject::connect(&start.window, &QQuickWindow::afterAnimating, logo, [&start, logo] {
            const auto way = logo->property("way").toReal();
            if (start.ways.isEmpty() || start.ways.last() != way) start.ways << way;
        });
        return true;
    };
    // History is as it always is, and the start screen has let go of everything.
    const auto arrived = [&](Start &start) {
        if (start.screen || start.history()->property("arriving").toBool() || start.history()->property("rise") != 0) return false;
        const int before = start.root->property("clicks").toInt();
        click(start.window);
        return QTest::qWaitFor([&] { return start.root->property("clicks") == before + 1; }, 1000);
    };

    const auto place = [](QQuickItem *item) { return item->mapRectToScene(item->boundingRect()); };
    {
        Start start;
        CHECK(begin(start, true, false, 40));
        // The logo is complete in the first pictures, with its mark in the background's color, and so is the line.
        const auto picture = start.window.grabWindow();
        const qreal scale = picture.devicePixelRatio();
        const auto at = [&](qreal x, qreal y) { return picture.pixelColor(qRound(x * scale), qRound(y * scale)); };
        CHECK(at(200, 150) == background && at(175, 150) == accent && at(5, 5) == background && at(200, 250) == background);
        auto *line = start.screen->findChild<QQuickItem *>("startLine"), *runner = line->findChild<QQuickItem *>("startRunner");
        auto *logo = start.screen->findChild<QQuickItem *>("startLogo");
        const auto lineAt = place(line), logoAt = place(logo);
        CHECK(at(place(runner).center().x(), lineAt.center().y()) == accent && at(lineAt.right() - 4, lineAt.center().y()) == QColor("#444444"));
        // Neither of them moves when History takes the start screen, whatever a menu bar takes of the window.
        start.startup->handOver(start.history());
        CHECK(place(line) == lineAt && place(logo) == logoAt && start.screen->parentItem() == start.history());
        CHECK(start.screen->property("threaded").toBool() == threaded);
        if (!threaded) {
            // The line goes on, also after a moment in which nothing could be drawn, and doesn't jump to make up for it.
            qreal before = runner->x(), farthest = 0;
            const auto step = QObject::connect(&start.window, &QQuickWindow::afterAnimating, runner, [&] {
                farthest = qMax(farthest, runner->x() - before);
                before = runner->x();
            });
            WAIT(farthest > 0);
            QThread::msleep(300);
            QTest::qWait(100);
            CHECK(farthest < line->width() * .1);
            QObject::disconnect(step);
        }
        // The cards still wait for a folder, so the logo stays where it is, however long that takes.
        QTest::qWait(700);
        CHECK(start.screen && start.ways == QList<qreal>{0} && start.history()->property("arriving").toBool());
        CHECK(start.screen->property("patience") == 30000);
        start.model.insert("reading", 0);
        WAIT(!start.screen);
        CHECK(start.ways.size() > 5 && std::is_sorted(start.ways.cbegin(), start.ways.cend()) && start.ways.last() > .9);
        CHECK(arrived(start));
        qInfo("PASS the logo waits for the cards and then goes to its place");
    }
    {
        // Where Qt draws in a thread of its own, the line moves without this one, also as a part of History.
        Start start;
        start.alone = 0;
        CHECK(begin(start, true, false));
        // So it also moves while the interface is created.
        CHECK((start.alone > 2) == threaded);
        start.screen->setProperty("threaded", true);
        auto *line = start.screen->findChild<QQuickItem *>("startLine");
        const auto time = line->property("time");
        for (const bool taken : {false, true}) {
            if (taken) start.startup->handOver(start.history());
            const auto row = [&] { return start.window.grabWindow().copy(place(line).toAlignedRect()); };
            const auto one = row();
            QTest::qWait(150);
            CHECK(one != row() && line->property("time") == time);
        }
        std::atomic_int pictures = 0;
        const auto count = QObject::connect(&start.window, &QQuickWindow::frameSwapped, &start.window, [&] { ++pictures; }, Qt::DirectConnection);
        QThread::msleep(300);
        QObject::disconnect(count);
        CHECK((pictures > 2) == threaded);
    }
    {
        // A drive that doesn't answer can't keep History away for good.
        Start start;
        CHECK(begin(start, true, false));
        start.startup->handOver(start.history());
        start.screen->setProperty("patience", 300);
        WAIT(!start.screen);
        CHECK(start.time.elapsed() > 300 && start.time.elapsed() < 2500);
        CHECK(arrived(start));
    }
    {
        // Cards on a slow drive don't hold up the others, but what's almost ready comes along.
        Start start;
        CHECK(begin(start, true, false));
        start.model.insert("reading", 8);
        start.startup->handOver(start.history());
        const auto waits = [&] { return start.screen && !start.screen->property("ready").toBool() && start.ways == QList<qreal>{0}; };
        QTest::qWait(300);
        CHECK(waits());
        start.model.insert("usable", true);
        for (int left = 7; left > 1; --left) {
            start.model.insert("reading", left);
            QTest::qWait(40);
            CHECK(waits());
        }
        // An answer can come while nothing is drawn.
        start.model.insert("reading", 1);
        QThread::msleep(300);
        QCoreApplication::processEvents();
        CHECK(waits());
        const qint64 since = start.time.elapsed();
        WAIT(!start.screen);
        CHECK(start.time.elapsed() - since < 2500);
        CHECK(arrived(start));
    }
    {
        // Keys go to where they always go, and a click to nothing. Neither ends the wait.
        Start start;
        CHECK(begin(start, true, false));
        start.startup->handOver(start.history());
        QTest::qWait(100);
        key(start.window, Qt::Key_A, "a");
        click(start.window);
        QTest::qWait(300);
        CHECK(start.screen && start.ways == QList<qreal>{0});
        CHECK(start.root->property("text") == "a" && start.root->property("clicks") == 0);
        start.model.insert("reading", 0);
        WAIT(!start.screen);
        CHECK(arrived(start));
    }
    {
        // A video that opens meanwhile has the window for itself.
        Start start;
        CHECK(begin(start, true, false));
        start.startup->handOver(start.history());
        QTest::qWait(100);
        start.history()->setVisible(false);
        QTest::qWait(1);
        QCoreApplication::processEvents();
        CHECK(!start.screen && start.ways == QList<qreal>{0});
        CHECK(!start.history()->property("arriving").toBool());
    }
    {
        // One that was already waiting never sees it.
        Start start;
        CHECK(begin(start, true, false));
        start.startup->handOver(nullptr);
        CHECK(!start.screen && !start.history()->property("arriving").toBool());
    }
    {
        // With reduced motion the logo stands still, and History is simply there.
        Start start;
        CHECK(begin(start, true, true));
        CHECK(!start.screen->findChild<QQuickItem *>("startLine")->isVisible());
        start.startup->handOver(start.history());
        QTest::qWait(100);
        CHECK(start.screen && start.ways == QList<qreal>{0});
        start.model.insert("reading", 0);
        WAIT(!start.screen);
        CHECK(start.ways.size() <= 2);
        CHECK(arrived(start));
    }
    {
        // Closing the window works while the start screen shows.
        Start start;
        CHECK(begin(start, true, false));
        start.startup->handOver(start.history());
        CHECK(start.window.close() && !start.window.isVisible());
    }
    qInfo("PASS the start screen never gets in the way");
    return 0;
}
#include "StartupTests.moc"
