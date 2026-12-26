#include "MenuChecks.h"
#include <QMap>
#include <QMenu>
#include <QSignalBlocker>
#include <vector>
#import <AppKit/AppKit.h>

static QString keys(NSMenuItem *item) {
    static const QMap<char16_t, QString> names{
        {NSLeftArrowFunctionKey, "←"}, {NSRightArrowFunctionKey, "→"}, {NSUpArrowFunctionKey, "↑"},
        {NSDownArrowFunctionKey, "↓"}, {NSBackspaceCharacter, "⌫"}, {u' ', "Space"}};
    const auto key = QString::fromNSString(item.keyEquivalent);
    if (key.isEmpty()) return {};
    const auto flags = item.keyEquivalentModifierMask;
    QString text;
    if (flags & NSEventModifierFlagControl) text += "⌃";
    if (flags & NSEventModifierFlagOption) text += "⌥";
    if (flags & NSEventModifierFlagShift) text += "⇧";
    if (flags & NSEventModifierFlagCommand) text += "⌘";
    return text + names.value(key[0].unicode(), key.toUpper());
}

// macOS adds commands of its own to Edit and View. Quit and the like are in the application menu.
static QList<NSMenuItem *> commands(QMenu &menu) {
    QList<NSMenuItem *> items;
    for (const auto *action : menu.actions())
        if (!action->isSeparator())
            if (NSMenuItem *item = [menu.toNSMenu() itemWithTitle:action->text().toNSString()]) items += item;
    return items;
}

static NSEvent *press(NSMenuItem *item) {
    return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:item.keyEquivalentModifierMask
                           timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:0 context:nil
                          characters:item.keyEquivalent charactersIgnoringModifiers:item.keyEquivalent isARepeat:NO keyCode:0];
}

QStringList openedMenu(QMenu &menu, const QString &command) {
    NSMenu *native = menu.toNSMenu();
    [native.delegate menuWillOpen:native];
    QStringList shown;
    for (NSMenuItem *item : commands(menu)) {
        const auto title = QString::fromNSString(item.title), text = keys(item);
        shown += text.isEmpty() ? title : title + '\t' + text;
        if (title == command) [native performKeyEquivalent:press(item)];
    }
    [native.delegate menuDidClose:native];
    return shown;
}

QStringList keysTakenWhenClosed(QMenu &menu) {
    NSMenu *native = menu.toNSMenu();
    [native.delegate menuWillOpen:native];
    QList<std::pair<QString, NSEvent *>> presses;
    for (NSMenuItem *item : commands(menu))
        if (item.keyEquivalent.length) presses.append({QString::fromNSString(item.title), press(item)});
    [native.delegate menuDidClose:native];
    // Only whether a menu takes the key matters here. Open File would wait in its dialog.
    std::vector<QSignalBlocker> blockers;
    for (auto *action : menu.actions()) blockers.emplace_back(action);
    QStringList taken;
    for (const auto &[title, event] : presses)
        if ([native performKeyEquivalent:event]) taken += title;
    return taken;
}
