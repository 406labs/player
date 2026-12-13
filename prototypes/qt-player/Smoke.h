#pragma once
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
