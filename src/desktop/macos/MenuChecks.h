#pragma once
#include <QStringList>

class QMenu;

// For the smoke test, which has no window and shows no menus.
// Opens a menu the way macOS does, without drawing it, and returns the player's commands in it,
// each with its keys after a tab in the notation macOS draws. While the menu is open, it also
// presses the keys of the command named by press.
QStringList openedMenu(QMenu &menu, const QString &press = {});
// Closes a menu, presses the keys it showed and returns the commands that took theirs,
// without running them.
QStringList keysTakenWhenClosed(QMenu &menu);
