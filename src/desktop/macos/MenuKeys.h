#pragma once

class QMenu;

// Shows the shortcut in each action's "keys" property, such as Ctrl+Alt+P, beside its command
// in the Mac menu. The player's QML handles those keys. A native menu item with a key takes it
// before QML does, so the items only have theirs while the menu is open.
void showMenuKeys(QMenu &menu);
