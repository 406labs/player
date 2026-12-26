#include "MenuKeys.h"
#include <QAction>
#include <QKeySequence>
#include <QMenu>
#include <QVariant>
#import <AppKit/AppKit.h>

static QKeyCombination combination(QString keys) {
    keys.replace("←", "Left").replace("→", "Right").replace("↑", "Up").replace("↓", "Down");
    const auto sequence = QKeySequence::fromString(keys, QKeySequence::PortableText);
    return sequence.isEmpty() ? QKeyCombination() : sequence[0];
}

static unichar character(Qt::Key key) {
    switch (key) {
    case Qt::Key_Left: return NSLeftArrowFunctionKey;
    case Qt::Key_Right: return NSRightArrowFunctionKey;
    case Qt::Key_Up: return NSUpArrowFunctionKey;
    case Qt::Key_Down: return NSDownArrowFunctionKey;
    case Qt::Key_Backspace: return NSBackspaceCharacter;
    default: return QChar::toLower(uint(key));
    }
}

static NSEventModifierFlags flags(Qt::KeyboardModifiers modifiers) {
    NSEventModifierFlags flags = 0;
    // Qt calls Command Ctrl on a Mac.
    if (modifiers & Qt::ControlModifier) flags |= NSEventModifierFlagCommand;
    if (modifiers & Qt::AltModifier) flags |= NSEventModifierFlagOption;
    if (modifiers & Qt::ShiftModifier) flags |= NSEventModifierFlagShift;
    if (modifiers & Qt::MetaModifier) flags |= NSEventModifierFlagControl;
    return flags;
}

static void setKeys(QMenu &menu, bool shown) {
    for (const auto *action : menu.actions()) {
        // An action with a real shortcut already shows it, and must keep it.
        if (!action->shortcut().isEmpty()) continue;
        const auto keys = combination(action->property("keys").toString());
        if (keys.key() == Qt::Key_unknown || !keys.key()) continue;
        // Settings and Quit aren't found here. Qt moves them to the application menu with their keys.
        NSMenuItem *item = [menu.toNSMenu() itemWithTitle:action->text().toNSString()];
        if (!item) continue;
        if (!shown) {
            item.keyEquivalent = @"";
            continue;
        }
        // Name the key QML answers to, not the one macOS would pick for the keyboard layout or language.
        item.allowsAutomaticKeyEquivalentLocalization = NO;
        item.allowsAutomaticKeyEquivalentMirroring = NO;
        const unichar key = character(keys.key());
        item.keyEquivalentModifierMask = flags(keys.keyboardModifiers());
        item.keyEquivalent = [NSString stringWithCharacters:&key length:1];
    }
}

void showMenuKeys(QMenu &menu) {
    QObject::connect(&menu, &QMenu::aboutToShow, &menu, [&menu] { setKeys(menu, true); });
    QObject::connect(&menu, &QMenu::aboutToHide, &menu, [&menu] { setKeys(menu, false); });
}
