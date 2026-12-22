#include "MenuBarStrip.h"
#include <QAction>
#include <QApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

MenuBarStrip::MenuBarStrip(QQuickWindow &window, QQuickItem &root, const QList<QMenu *> &list)
    : window(window), root(root) {
    QStringList titles;
    for (auto *menu : list) {
        menus.append(menu);
        titles.append(menu->title());
    }
    QQmlComponent component(qmlEngine(&root), QUrl("qrc:/MenuStrip.qml"));
    strip.reset(qobject_cast<QQuickItem *>(component.createWithInitialProperties({
        {"player", QVariant::fromValue<QObject *>(&root)},
        {"controller", QVariant::fromValue<QObject *>(this)},
        {"titles", titles},
    })));
    if (!strip) {
        qWarning().noquote() << component.errorString();
        return;
    }
    strip->setParentItem(window.contentItem());
    for (int i = 0; i < list.size(); ++i) {
        connect(list[i], &QMenu::aboutToHide, this, [this, i] {
            if (current != i) return;
            current = -1;
            strip->setProperty("openIndex", -1);
            // A command runs after its menu hides. Forget the field only when no
            // other menu has opened in its place.
            QTimer::singleShot(0, this, [this] { if (current < 0) target = nullptr; });
        });
    }
    // Alt on its own has no shortcut, and an open menu takes the keys and the
    // pointer, so watch the whole application.
    qApp->installEventFilter(this);
}

MenuBarStrip::~MenuBarStrip() = default;

QQuickItem *MenuBarStrip::title(int index) const {
    const auto name = QStringLiteral("menuTitle_%1").arg(index);
    QList<QQuickItem *> pending{strip.get()};
    while (!pending.isEmpty()) {
        auto *item = pending.takeFirst();
        if (item->objectName() == name) return item;
        pending.append(item->childItems());
    }
    return nullptr;
}

int MenuBarStrip::titleAt(const QPointF &global) const {
    if (!strip || !strip->isVisible()) return -1;
    const QPointF point = window.mapFromGlobal(global);
    for (int i = 0; i < menus.size(); ++i) {
        auto *item = title(i);
        if (item && item->isVisible() && item->mapRectToScene(item->boundingRect()).contains(point)) return i;
    }
    return -1;
}

void MenuBarStrip::open(int index, bool keyboard) {
    if (!strip || index < 0 || index >= menus.size() || !menus[index]) return;
    if (keyboard && !root.property("canOpenMenu").toBool()) return;
    if (current >= 0 && menus[current]) menus[current]->hide();
    // Before the first menu takes the keys, remember who had them. Switching menus keeps it.
    else target = QGuiApplication::focusObject();
    // A hidden bar shows over the video while one of its menus is open.
    strip->setProperty("peeking", !strip->property("shown").toBool());
    auto *item = title(index);
    if (!item) return;
    QMenu *menu = menus[index];
    // Wayland places a popup relative to its parent window.
    menu->winId();
    if (auto *handle = menu->windowHandle()) handle->setTransientParent(&window);
    current = index;
    strip->setProperty("openIndex", index);
    const QRectF place = item->mapRectToScene(item->boundingRect());
    menu->popup(window.mapToGlobal(place.bottomLeft().toPoint()));
    if (keyboard) {
        // Down selects the first command as the platform's style would, without
        // opening its submenu as setActiveAction does.
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QCoreApplication::sendEvent(menu, &down);
    }
}

void MenuBarStrip::switchTo(int index, bool keyboard) {
    // Leave the open menu's event handler before replacing it.
    QTimer::singleShot(0, this, [this, index, keyboard] {
        if (current >= 0 && current != index) open(index, keyboard);
    });
}

bool MenuBarStrip::inOpenMenu(QObject *object) const {
    if (current < 0 || !qobject_cast<QMenu *>(object)) return false;
    // A submenu belongs to the menu it was added to.
    for (; object; object = object->parent())
        if (object == menus[current]) return true;
    return false;
}

bool MenuBarStrip::menuEvent(QMenu *menu, QEvent *event) {
    switch (event->type()) {
    case QEvent::MouseMove: {
        // Pointing at another title while a menu is open switches to its menu.
        const int other = titleAt(static_cast<QMouseEvent *>(event)->globalPosition());
        if (other >= 0 && other != current) switchTo(other, false);
        return false;
    }
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        // A press on the open menu's title closes it; on another title, opens that one.
        const int other = titleAt(static_cast<QMouseEvent *>(event)->globalPosition());
        if (other < 0) return false;
        if (other == current) menus[current]->hide();
        else switchTo(other, false);
        return true;
    }
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        const auto *active = menu->activeAction();
        const bool top = menu == menus[current];
        // Left closes a submenu, and Right opens one, as in other menu bars. Otherwise
        // they move to the next menu, also from inside a submenu.
        const int step = key->key() == Qt::Key_Left ? (top ? -1 : 0) : key->key() == Qt::Key_Right ? 1 : 0;
        if (!step || (step > 0 && active && active->menu() && active->isEnabled())) return false;
        switchTo((current + step + menus.size()) % menus.size(), true);
        return true;
    }
    default:
        return false;
    }
}

bool MenuBarStrip::eventFilter(QObject *watched, QEvent *event) {
    if (!strip) return QObject::eventFilter(watched, event);
    if (inOpenMenu(watched) && menuEvent(static_cast<QMenu *>(watched), event)) return true;
    switch (event->type()) {
    case QEvent::ShortcutOverride:
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->isAutoRepeat()) break;
        if (key->key() != Qt::Key_Alt) {
            // Any other key cancels a pending Alt, also one that Qt takes as a shortcut such
            // as Alt+[. That key never reaches the window: only its ShortcutOverride does.
            if (event->type() != QEvent::KeyRelease) altAlone = false;
            break;
        }
        // Key events reach the window first, then its items.
        if (watched != &window) break;
        if (event->type() == QEvent::KeyPress) altAlone = !(key->modifiers() & ~Qt::AltModifier);
        else if (event->type() == QEvent::KeyRelease && altAlone) {
            altAlone = false;
            QMetaObject::invokeMethod(strip.get(), "toggle");
        }
        break;
    }
    // Alt held for a shortcut, a click or for switching windows doesn't count.
    case QEvent::Shortcut:
    case QEvent::MouseButtonPress:
    case QEvent::Wheel:
        altAlone = false;
        break;
    // A menu's own window can lose focus after the player has it back.
    case QEvent::FocusOut:
    case QEvent::WindowDeactivate:
        if (watched == &window) altAlone = false;
        break;
    default: break;
    }
    return QObject::eventFilter(watched, event);
}
