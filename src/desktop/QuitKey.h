#pragma once
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>

namespace QuitKey {
// Settings can have a window of its own. A field there can wait until it loses the keys before it applies what was
// typed, such as the subtitle font. To close Player someone goes to its window first, which takes the keys from the
// field. Ctrl+Q works from any window, so call this before it quits.
inline void leaveField(const QQuickWindow &player) {
    const auto *typed = qobject_cast<QQuickWindow *>(QGuiApplication::focusWindow());
    if (typed && typed != &player && typed->activeFocusItem()) typed->activeFocusItem()->setFocus(false);
}
}
