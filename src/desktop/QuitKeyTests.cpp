// Presses Ctrl+Q over Player's own kind of panel and its own question, with input that takes Qt's real path,
// shortcuts included. A headless Player can't check this, because its window never has the keys.
#include "QuitKey.h"
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <memory>

#define CHECK(test) do { if (!(test)) { qCritical() << "FAIL line" << __LINE__ << #test; return 1; } } while (false)
#define WAIT(test) CHECK(QTest::qWaitFor([&] { return bool(test); }, 5000))

int main(int argc, char **argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    int quits = 0;
    // What the question asks for.
    QQmlComponent stubs(&engine);
    stubs.setData(R"(import QtQuick
        QtObject {
            property bool asking: false
            property int answers: 0
            function keep() { answers++; asking = false }
            function stop() { answers++; asking = false }
            function stay() { asking = false }
            signal changed()
            property bool busy: true
            property real overall: .5
            property real progress: .5
            property string timeLeft
            property string activity: "Translating"
            property color text: "black"
            property color muted: "gray"
            property color ink: "black"
            property color accent: "blue"
            property color accentInk: "white"
            property color border: "gray"
            property color track: "silver"
            property color field: "silver"
            property color button: "white"
            function surface(amount) { return "white" }
        })", QUrl());
    std::unique_ptr<QObject> stub(stubs.create());
    CHECK(stub);
    for (const char *name : {"openSubtitles", "creation", "ui"}) engine.rootContext()->setContextProperty(name, stub.get());
    // Stands in for Player.qml. The address lets it find Player's own files.
    QQmlComponent player(&engine);
    player.setData(R"(import QtQuick
        import QtQuick.Controls.Basic
        Item {
            id: root
            property int others: 0
            property string saved: "Font"
            QuitKey {}
            Shortcut { sequences: ["M", "Ctrl+O", "Ctrl+Shift+Q"]; onActivated: others++ }
            TextField { objectName: "field"; width: 100; height: 20 }
            PanelPopup {
                objectName: "panel"; width: 200; height: 100; modal: true; focus: true
                TextField { objectName: "panelField"; focus: true; text: root.saved; onEditingFinished: root.saved = text }
            }
            PanelPopup { objectName: "firm"; width: 200; height: 100; modal: true; focus: true; closePolicy: Popup.NoAutoClose }
            PanelPopup { objectName: "small"; width: 200; height: 100 }
            Menu { objectName: "menu"; MenuItem { text: "Command" } }
            LeaveQuestion {}
            Window {
                objectName: "second"; width: 200; height: 100
                FocusScope {
                    focus: true
                    TextField { objectName: "secondField"; focus: true; text: root.saved; onEditingFinished: root.saved = text }
                }
            }
        })", QUrl("qrc:/Scene.qml"));
    std::unique_ptr<QQuickItem> root(qobject_cast<QQuickItem *>(player.create()));
    if (!root) qCritical().noquote() << player.errorString();
    CHECK(root);
    QQuickWindow window;
    QObject::connect(&engine, &QQmlEngine::quit, &app, [&] { QuitKey::leaveField(window); ++quits; });
    window.resize(800, 500);
    root->setParentItem(window.contentItem());
    root->setSize(window.size());
    window.show();
    window.requestActivate();
    CHECK(QTest::qWaitForWindowActive(&window));

    // A held key repeats, and still quits once.
    const auto quitsOnce = [&](QWindow &pressed) {
        const int before = quits;
        QTest::simulateEvent(&pressed, true, Qt::Key_Q, Qt::ControlModifier, {}, false);
        for (int i = 0; i < 3; ++i) QTest::simulateEvent(&pressed, true, Qt::Key_Q, Qt::ControlModifier, {}, true);
        QTest::simulateEvent(&pressed, false, Qt::Key_Q, Qt::ControlModifier, {}, false);
        QCoreApplication::processEvents();
        if (quits == before + 1) return true;
        qCritical() << "Ctrl+Q quit" << quits - before << "times";
        return false;
    };
    const auto others = [&] {
        const int before = root->property("others").toInt();
        QTest::keyClick(&window, Qt::Key_M);
        QTest::keyClick(&window, Qt::Key_O, Qt::ControlModifier);
        QTest::keyClick(&window, Qt::Key_Q, Qt::ControlModifier | Qt::ShiftModifier);
        QCoreApplication::processEvents();
        return root->property("others").toInt() - before;
    };
    const auto focused = [&](const char *name) {
        auto *item = root->findChild<QQuickItem *>(name);
        return item && item->hasActiveFocus() && QGuiApplication::focusObject() == item;
    };

    // Nothing is open, so all shortcuts work. One of them is only Ctrl+Q with another key.
    CHECK(others() == 3);
    CHECK(quits == 0);
    CHECK(quitsOnce(window));
    root->findChild<QQuickItem *>("field")->forceActiveFocus();
    WAIT(focused("field"));
    CHECK(quitsOnce(window));

    // Over each popup it's the only one that works.
    for (const char *name : {"panel", "firm", "small", "menu"}) {
        auto *popup = root->findChild<QObject *>(name);
        CHECK(popup);
        QMetaObject::invokeMethod(popup, "open");
        WAIT(popup->property("opened").toBool());
        const bool typing = name == QByteArray("panel");
        if (typing) {
            WAIT(focused("panelField"));
            QTest::keyClick(&window, 's');
        }
        qInfo() << "over" << name;
        CHECK(quitsOnce(window));
        CHECK(others() == 0);
        CHECK(quitsOnce(window));
        CHECK(popup->property("opened").toBool());
        // Closing Player's window doesn't apply a field in the middle of typing either.
        if (typing) CHECK(focused("panelField") && root->property("saved") == "Font");
        QMetaObject::invokeMethod(popup, "close");
        WAIT(!popup->property("visible").toBool());
    }

    // Player's own question, which stays unanswered.
    auto *question = root->findChild<QObject *>("leaveQuestion");
    CHECK(question);
    stub->setProperty("asking", true);
    WAIT(question->property("opened").toBool() && focused("leaveKeep"));
    // Neither a held key nor a second press answers it.
    CHECK(quitsOnce(window));
    CHECK(quitsOnce(window));
    CHECK(others() == 0);
    CHECK(question->property("opened").toBool() && stub->property("asking").toBool() && stub->property("answers").toInt() == 0);
    QTest::keyClick(&window, Qt::Key_Return);
    WAIT(!question->property("visible").toBool() && stub->property("answers").toInt() == 1);

    // Settings and the equalizer can have a window of their own.
    auto *second = root->findChild<QQuickWindow *>("second");
    CHECK(second);
    second->show();
    second->requestActivate();
    CHECK(QTest::qWaitForWindowActive(second));
    WAIT(focused("secondField"));
    root->setProperty("saved", "Mono");
    QTest::keyClick(second, 's');
    CHECK(root->property("saved") == "Mono");
    // Someone who closes Player's window goes there first, which applies what they typed here.
    CHECK(quitsOnce(*second));
    CHECK(root->property("saved") == "Monos");
    qInfo("PASS Ctrl+Q quits once, whatever is open");
    return 0;
}
