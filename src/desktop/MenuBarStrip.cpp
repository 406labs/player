#include "MenuBarStrip.h"
#include <QAction>
#include <QApplication>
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

bool MenuBarStrip::menuEvent(int index, QEvent *event) {
    switch (event->type()) {
    case QEvent::MouseMove: {
        // Pointing at another title while a menu is open switches to its menu.
        const int other = titleAt(static_cast<QMouseEvent *>(event)->globalPosition());
        if (other >= 0 && other != index) switchTo(other, false);
        return false;
    }
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        // A press on the open menu's title closes it; on another title, opens that one.
        const int other = titleAt(static_cast<QMouseEvent *>(event)->globalPosition());
        if (other < 0) return false;
        if (other == index) menus[index]->hide();
        else switchTo(other, false);
        return true;
    }
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        const auto *active = menus[index]->activeAction();
        const int step = key->key() == Qt::Key_Left ? -1 : key->key() == Qt::Key_Right ? 1 : 0;
        // Right opens a submenu first, as in other menu bars.
        if (!step || (step > 0 && active && active->menu() && active->isEnabled())) return false;
        switchTo((index + step + menus.size()) % menus.size(), true);
        return true;
    }
    default:
        return false;
    }
}

bool MenuBarStrip::eventFilter(QObject *watched, QEvent *event) {
    if (!strip) return QObject::eventFilter(watched, event);
    if (current >= 0 && watched == menus[current] && menuEvent(current, event)) return true;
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
