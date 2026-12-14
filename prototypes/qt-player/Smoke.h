#pragma once
#include <QCoreApplication>
#include <QEventLoop>

// Offscreen tests inject their own input synchronously. Native keystrokes can
// otherwise invoke the macOS Quit menu while Quick still owns pending delegates.
inline void processSmokeEvents() {
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

class QOpenGLContext;
class QOffscreenSurface;
class QQuickRenderControl;
class QQuickWindow;
class QQuickItem;
class Playback;
class QString;
int runPresentationSmoke(QQuickWindow &, QQuickItem &, Playback &);
int runSmoke(QOpenGLContext &, QOffscreenSurface &, QQuickRenderControl &, QQuickWindow &,
             QQuickItem &, Playback &, const QString &output, int soakSeconds, int benchmark);
