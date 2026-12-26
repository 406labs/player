#pragma once
#include <QByteArray>
#include <QList>

// Keeps a --headless run out of the Dock and the app switcher, however it was started.
// macOS reads this when the process creates its application, so call it before that.
void hideHeadlessRun(const QList<QByteArray> &arguments);
// Whether macOS lists this process as a normal app.
bool shownInDock();
