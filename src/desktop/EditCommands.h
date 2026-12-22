#pragma once
#include <functional>

class QAction;
class QMenu;
class QObject;
class QString;

// Adds Undo, Redo, Cut, Copy, Paste and Select All to edit. Each acts on the object that
// target returns, asked again when the menu opens and when the command runs. add puts a
// command in the menu with the keys it names.
void addEditCommands(QMenu &edit, const std::function<QObject *()> &target,
                     const std::function<QAction *(const QString &text, const QString &keys,
                                                   std::function<void()> run)> &add);
