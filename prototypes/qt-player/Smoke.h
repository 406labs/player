#pragma once
class QOpenGLContext;
class QOffscreenSurface;
class QQuickRenderControl;
class QQuickWindow;
class QQuickItem;
class Playback;
class QString;
int runSmoke(QOpenGLContext &, QOffscreenSurface &, QQuickRenderControl &, QQuickWindow &,
             QQuickItem &, Playback &, const QString &media, const QString &output);
