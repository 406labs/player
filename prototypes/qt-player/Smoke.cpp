#include "Smoke.h"
#include "Playback.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QOffscreenSurface>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQmlContext>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QQuickItem>
#include <QThread>
#include <cmath>

// Render the same QML scene and libmpv FBO as the interactive app, without mapping a window.
int runSmoke(QOpenGLContext &gl, QOffscreenSurface &surface, QQuickRenderControl &control,
             QQuickWindow &window, QQuickItem &root, Playback &player, const QString &media, const QString &output) {
    if (!control.initialize()) { qCritical("Cannot initialize the Qt Quick renderer"); return 2; }
    auto *functions = gl.functions();
    qInfo("Qt %s, GL %s, renderer %s", qVersion(), functions->glGetString(GL_VERSION), functions->glGetString(GL_RENDERER));
    std::unique_ptr<QOpenGLFramebufferObject> target;
    const auto frame = [&] {
        gl.makeCurrent(&surface);
        if (!target || target->size() != window.size()) {
            target = std::make_unique<QOpenGLFramebufferObject>(window.size());
            window.setRenderTarget(QQuickRenderTarget::fromOpenGLTexture(target->texture(), target->size()));
        }
        control.polishItems(); control.beginFrame(); control.sync(); control.render(); control.endFrame();
    };
    const auto capture = [&] { frame(); return target->toImage(); };
    auto until = [&](const char *name, auto passed) {
        QElapsedTimer timeout; timeout.start();
        do {
            QCoreApplication::processEvents();
            frame();
            if (!player.error.isEmpty()) break;
            if (passed()) { qInfo("PASS %s", name); return true; }
            QThread::msleep(15);
        } while (timeout.elapsed() < 12000);
        if (!output.isEmpty()) capture().save(output + ".failed.png");
        qCritical().noquote() << "FAIL" << name << player.error << "time" << player.position << "/" << player.duration;
        return false;
    };
    const auto orientedVideo = [&] {
        const QImage im = capture();
        const int videoHeight = im.height()-46;
        QColor top = im.pixelColor(im.width()/2, videoHeight/4);
        QColor bottom = im.pixelColor(im.width()/2, videoHeight*3/4);
        return top.red() > top.blue()+80 && bottom.blue() > bottom.red()+80;
    };
    const auto whitePixels = [&] {
        QImage im = capture();
        int count = 0;
        for (int y = im.height()/2; y < im.height()-46; ++y)
            for (int x = im.width()/5; x < im.width()*4/5; ++x) {
                auto c = im.pixelColor(x,y);
                if (c.red()>200 && c.green()>200 && c.blue()>200) ++count;
            }
        return count;
    };
    auto test = [&] {
        if (!until("playback and correctly oriented video pixels", [&] { return player.position > .1 && orientedVideo(); })) return false;
        char *hwdec = mpv_get_property_string(player.handle(), "hwdec-current");
        qInfo("Active video decoder backend: %s", hwdec ? hwdec : "unreported");
        mpv_free(hwdec);
        player.togglePause();
        if (!until("pause", [&] { return player.paused; })) return false;
        player.seek(4);
        if (!until("exact seek", [&] { return std::abs(player.position - 4.) < .2; })) return false;
        if (!until("visible subtitle glyphs", [&] { return whitePixels() > 70; })) return false;
        if (!output.isEmpty() && !capture().save(output)) { qCritical("Could not save capture"); return false; }
        player.toggleSubtitles();
        if (!until("subtitle toggle removes glyphs", [&] { return !player.subtitles && whitePixels() < 20; })) return false;
        auto *timeline = root.findChild<QQuickItem *>("timeline");
        auto *pip = root.findChild<QQuickItem *>("pipButton");
        if (!timeline || !pip) return false;
        const auto pointer = [&](QQuickItem *item, qreal fraction, QEvent::Type type) {
            QPointF point = item->mapToScene({item->width()*fraction, item->height()/2});
            bool move = type == QEvent::MouseMove;
            QMouseEvent event(type, point, point, point, move ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        };
        const auto click = [&](QQuickItem *item, qreal fraction) {
            pointer(item, fraction, QEvent::MouseButtonPress);
            pointer(item, fraction, QEvent::MouseButtonRelease);
        };
        pointer(timeline, .42, QEvent::MouseMove);
        if (!until("QML timeline hover decodes preview", [&] { return !player.preview.isEmpty(); })) return false;
        click(timeline, .5);
        if (!until("QML timeline click seeks", [&] { return std::abs(player.position-player.duration*.5) < .4; })) return false;
        pointer(pip, .5, QEvent::MouseMove);
        click(pip, .5);
        if (!until("compact video and floating window flag", [&] {
            return root.property("compact").toBool() && window.width() == 380 &&
                window.flags().testFlag(Qt::WindowStaysOnTopHint) && orientedVideo();
        })) return false;
        window.resize(432, 290);
        if (!until("resized PiP keeps video", orientedVideo)) return false;
        click(pip, .5);
        if (!until("restored window geometry", [&] { return !root.property("compact").toBool() && window.size() == QSize(800,546) && orientedVideo(); })) return false;
        auto *full = root.findChild<QQuickItem *>("fullButton");
        if (!full) return false;
        click(full, .5);
        if (!until("fullscreen state", [&] { return window.windowState() == Qt::WindowFullScreen; })) return false;
        click(full, .5);
        if (!until("exit fullscreen", [&] { return window.windowState() == Qt::WindowNoState; })) return false;
        player.open(media);
        return until("resume on reopen", [&] { return player.duration > 5 && std::abs(player.position-player.duration*.5) < .4; });
    };
    const bool success = test();
    gl.makeCurrent(&surface);
    window.setRenderTarget({});
    control.invalidate();
    return success ? 0 : 1;
}
