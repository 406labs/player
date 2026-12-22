// Drives the Linux and Windows menu bar with input that takes Qt's real path, shortcuts
// included: F10, mnemonics, arrows, the pointer, Alt on its own and Alt shortcuts.
#include "MenuBarStrip.h"
#include "EditCommands.h"
#include <QClipboard>
#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <memory>

#define CHECK(test) do { if (!(test)) { qCritical() << "FAIL line" << __LINE__ << #test; return 1; } } while (false)
#define WAIT(test) CHECK(QTest::qWaitFor([&] { return bool(test); }, 2000))

int main(int argc, char **argv) {
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent stubs(&engine);
    stubs.setData(R"(import QtQuick
        QtObject {
            property var appearance: ({})
            property bool fullscreen: false
            property bool compact: false
            property color background: "white"
            property color border: "gray"
            property color track: "silver"
            property color field: "gainsboro"
            property color text: "black"
        })", QUrl());
    std::unique_ptr<QObject> stub(stubs.create());
    CHECK(stub);
    for (const char *name : {"prefs", "shell", "ui"}) engine.rootContext()->setContextProperty(name, stub.get());
    // Stands in for Player.qml: the state the bar reads and the clip shortcuts.
    QQmlComponent player(&engine);
    player.setData(R"(import QtQuick
        Item {
            property bool canOpenMenu: true
            property bool menuBarOpen: false
            property int starts: 0
            property int ends: 0
            property int mutes: 0
            Shortcut { sequence: "Alt+["; onActivated: starts++ }
            Shortcut { sequence: "Alt+]"; onActivated: ends++ }
            Shortcut { sequence: "M"; onActivated: mutes++ }
            TextInput { objectName: "fieldA"; text: "alpha"; width: 100; height: 20; y: 100 }
            TextInput { objectName: "fieldB"; text: "bravo"; width: 100; height: 20; y: 140 }
        })", QUrl());
    std::unique_ptr<QQuickItem> root(qobject_cast<QQuickItem *>(player.create()));
    CHECK(root);
    QQuickWindow window;
    window.resize(800, 500);
    root->setParentItem(window.contentItem());
    root->setSize(window.size());

    window.show();
    window.requestActivate();
    CHECK(QTest::qWaitForWindowActive(&window));
    auto *fieldA = root->findChild<QQuickItem *>("fieldA");
    auto *fieldB = root->findChild<QQuickItem *>("fieldB");
    CHECK(fieldA && fieldB);
    const auto focus = [&](QQuickItem *field) {
        // The offscreen platform leaves no window active once a menu closes.
        window.requestActivate();
        if (!QTest::qWaitForWindowActive(&window)) return false;
        field->forceActiveFocus();
        QMetaObject::invokeMethod(field, "deselect");
        return QTest::qWaitFor([&] { return QGuiApplication::focusObject() == field; }, 2000);
    };
    const auto selection = [](QQuickItem *field) { return field->property("selectedText").toString(); };
    const auto addTo = [](QMenu &menu) {
        return [&menu](const QString &text, const QString &, std::function<void()> run) {
            return menu.addAction(text, std::move(run));
        };
    };
    const auto command = [](QMenu &menu, const QString &text) {
        for (auto *action : menu.actions()) if (action->text() == text) return action;
        return static_cast<QAction *>(nullptr);
    };

    // The macOS menu bar never takes the keys, so its Edit commands act on the field in
    // focus when they run, whether or not Edit opened since the focus moved.
    {
        QMenu edit("&Edit");
        addEditCommands(edit, QGuiApplication::focusObject, addTo(edit));
        auto *selectAll = command(edit, "Select All");
        CHECK(selectAll);
        CHECK(focus(fieldA));
        selectAll->trigger();
        CHECK(selection(fieldA) == "alpha");
        Q_EMIT edit.aboutToShow();
        Q_EMIT edit.aboutToHide();
        CHECK(focus(fieldB));
        selectAll->trigger();
        CHECK(selection(fieldB) == "bravo");
        CHECK(focus(fieldA));
    }
#ifdef Q_OS_MACOS
    qInfo("PASS edit commands");
    return 0;
#endif

    std::vector<std::unique_ptr<QMenu>> owned;
    QList<QMenu *> menus;
    int triggered = 0;
    for (const auto *title : {"&File", "&Edit", "&Playback", "&View", "&Help"}) {
        owned.push_back(std::make_unique<QMenu>(title));
        menus.append(owned.back().get());
        owned.back()->addAction(QString(title).remove('&') + " command", [&] { ++triggered; });
        owned.back()->addAction("Unavailable")->setEnabled(false);
    }
    // As in the real View menu, a submenu comes first.
    menus[3]->insertMenu(menus[3]->actions().first(), new QMenu("Aspect Ratio", menus[3]))->menu()->addAction("16:9");
    // An open menu takes the keys, so Edit acts on the field the bar remembers.
    MenuBarStrip *strips = nullptr;
    addEditCommands(*menus[1], [&] { return strips ? strips->editTarget() : nullptr; }, addTo(*menus[1]));
    MenuBarStrip bar(window, *root, menus);
    strips = &bar;
    CHECK(bar.item());
    auto *strip = bar.item();
    auto *background = strip->findChild<QQuickItem *>("menuBar");
    CHECK(background);
    const auto hidden = [&] { return stub->property("appearance").toMap().value("menuBarHidden").toBool(); };
    const auto open = [&]() -> int {
        for (int i = 0; i < menus.size(); ++i) if (menus[i]->isVisible()) return i;
        return -1;
    };
    const auto centre = [&](int index) {
        QQuickItem *title = nullptr;
        QList<QQuickItem *> pending{strip};
        while (!title && !pending.isEmpty()) {
            auto *item = pending.takeFirst();
            if (item->objectName() == QString("menuTitle_%1").arg(index)) title = item;
            pending.append(item->childItems());
        }
        return title ? title->mapToScene(title->boundingRect().center()).toPoint() : QPoint(-1, -1);
    };
    const auto key = [&](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        // The offscreen platform activates a menu and leaves no window active once it
        // closes. Desktops keep the player active, as this does.
        if (open() < 0 && QGuiApplication::focusWindow() != &window) {
            window.requestActivate();
            QTest::qWaitForWindowActive(&window);
        }
        QTest::keyClick(&window, key, modifiers);
        QCoreApplication::processEvents();
    };
    const auto closeAll = [&] {
        key(Qt::Key_Escape);
        return QTest::qWaitFor([&] { return open() < 0 && !root->property("menuBarOpen").toBool(); }, 2000);
    };

    // The bar shows in a window and takes its height from the top.
    WAIT(strip->property("shown").toBool() && background->isVisible() && strip->height() > 0);

    // F10 opens File on its first available command, and the arrows move between menus.
    key(Qt::Key_F10);
    WAIT(open() == 0 && root->property("menuBarOpen").toBool());
    CHECK(menus[0]->activeAction() == menus[0]->actions().first());
    key(Qt::Key_Right);
    WAIT(open() == 1 && menus[1]->activeAction() == menus[1]->actions().first());
    key(Qt::Key_Left);
    key(Qt::Key_Left);
    WAIT(open() == 4);
    // A window shortcut doesn't fire while a menu has the keys.
    key(Qt::Key_M);
    CHECK(root->property("mutes").toInt() == 0);
    CHECK(closeAll());
    // Return runs the selected command.
    key(Qt::Key_F10);
    WAIT(open() == 0);
    key(Qt::Key_Return);
    WAIT(triggered == 1 && open() < 0);

    // Alt with a title's letter opens that menu and leaves the bar alone.
    key(Qt::Key_H, Qt::AltModifier);
    WAIT(open() == 4);
    CHECK(closeAll());
    key(Qt::Key_V, Qt::AltModifier);
    // The keyboard selects the submenu without opening it, and Right opens it before
    // it moves to the next menu.
    WAIT(open() == 3 && menus[3]->activeAction() && menus[3]->activeAction()->menu());
    QTest::qWait(400);
    CHECK(!menus[3]->activeAction()->menu()->isVisible());
    key(Qt::Key_Right);
    WAIT(menus[3]->activeAction()->menu()->isVisible() && open() == 3);
    // Left closes the submenu, and Right on one of its commands moves to the next menu.
    key(Qt::Key_Left);
    WAIT(!menus[3]->activeAction()->menu()->isVisible() && open() == 3);
    key(Qt::Key_Right);
    WAIT(menus[3]->activeAction()->menu()->isVisible());
    key(Qt::Key_Right);
    WAIT(open() == 4 && menus[4]->activeAction() == menus[4]->actions().first());
    CHECK(closeAll());

    // Edit acts on the field that had the keys, also when the bar opened on another menu,
    // and forgets it once the menus close.
    CHECK(focus(fieldA));
    QMetaObject::invokeMethod(fieldA, "selectAll");
    QGuiApplication::clipboard()->clear();
    key(Qt::Key_F10);
    WAIT(open() == 0);
    key(Qt::Key_Right);
    WAIT(open() == 1 && bar.editTarget() == fieldA);
    auto *copy = command(*menus[1], "Copy");
    CHECK(copy && copy->isEnabled());
    menus[1]->setActiveAction(copy);
    key(Qt::Key_Return);
    WAIT(QGuiApplication::clipboard()->text() == "alpha" && open() < 0);
    WAIT(!bar.editTarget());
    CHECK(!hidden() && strip->property("shown").toBool());

    // The pointer opens a menu, switches by pointing at another title and closes on its title.
    QTest::mouseClick(&window, Qt::LeftButton, {}, centre(0));
    WAIT(open() == 0);
    QTest::mouseMove(&window, centre(2));
    WAIT(open() == 2);
    QTest::mouseClick(&window, Qt::LeftButton, {}, centre(2));
    WAIT(open() < 0 && !root->property("menuBarOpen").toBool());

    // Alt on its own hides the bar and keeps the choice, and brings it back.
    key(Qt::Key_Alt);
    WAIT(hidden() && !background->isVisible() && strip->height() == 0);
    key(Qt::Key_Alt);
    WAIT(!hidden() && background->isVisible() && strip->height() > 0);

    // The clip shortcuts use Alt too, but leave the bar and its saved choice alone,
    // whether it shows or not.
    for (bool before : {false, true}) {
        if (before) {
            key(Qt::Key_Alt);
            WAIT(hidden());
        }
        for (const char *count : {"starts", "ends"}) {
            const int done = root->property(count).toInt();
            key(count == QByteArray("starts") ? Qt::Key_BracketLeft : Qt::Key_BracketRight, Qt::AltModifier);
            WAIT(root->property(count).toInt() == done + 1);
            QTest::qWait(50);
            CHECK(hidden() == before && background->isVisible() == !before);
        }
    }

    // A hidden bar still opens from the keyboard, over the video, and goes away with its menu.
    key(Qt::Key_F10);
    WAIT(open() == 0 && background->isVisible() && strip->height() == 0);
    CHECK(closeAll());
    WAIT(!background->isVisible());
    key(Qt::Key_Alt);
    WAIT(!hidden() && background->isVisible());

    // Full screen and Picture in Picture hide the bar. Alt shows it over the video and
    // hides it again without changing the choice, and leaving brings the bar back.
    for (const char *mode : {"fullscreen", "compact"}) {
        stub->setProperty(mode, true);
        WAIT(!background->isVisible() && strip->height() == 0);
        key(Qt::Key_Alt);
        WAIT(background->isVisible() && strip->height() == 0);
        key(Qt::Key_Alt);
        WAIT(!background->isVisible());
        key(Qt::Key_P, Qt::AltModifier);
        WAIT(open() == 2 && background->isVisible());
        CHECK(closeAll());
        WAIT(!background->isVisible());
        CHECK(!hidden());
        stub->setProperty(mode, false);
        WAIT(background->isVisible() && strip->height() > 0);
    }
    // A bar the user hid stays hidden after full screen and Picture in Picture.
    key(Qt::Key_Alt);
    WAIT(hidden());
    for (const char *mode : {"fullscreen", "compact"}) {
        stub->setProperty(mode, true);
        key(Qt::Key_Alt);
        WAIT(background->isVisible());
        stub->setProperty(mode, false);
        WAIT(!background->isVisible() && strip->height() == 0 && hidden());
    }

    // Nothing opens from the keyboard while the player has a dialog in the way.
    root->setProperty("canOpenMenu", false);
    key(Qt::Key_F10);
    key(Qt::Key_F, Qt::AltModifier);
    QTest::qWait(50);
    CHECK(open() < 0);
    qInfo("PASS menu bar");
    return 0;
}
