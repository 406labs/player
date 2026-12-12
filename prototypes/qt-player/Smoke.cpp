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
             QQuickWindow &window, QQuickItem &root, Playback &player, const QString &output) {
    if (!control.initialize()) { qCritical("Cannot initialize the Qt Quick renderer"); return 2; }
    auto item = [&](const char *name) { return root.findChild<QQuickItem *>(name); };
    auto *video = item("video");
    auto *rail = item("rail");
    if (!video || !rail) return 2;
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
        const int videoHeight = int(video->height());
        QColor top = im.pixelColor(im.width()/2, videoHeight/4);
        QColor bottom = im.pixelColor(im.width()/2, videoHeight*3/4);
        return top.red() > top.blue()+80 && bottom.blue() > bottom.red()+80;
    };
    const auto whitePixels = [&] {
        QImage im = capture();
        int count = 0;
        for (int y = im.height()/2; y < video->height(); ++y)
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
            if (!item) { player.fail("Missing control"); return; }
            pointer(item, fraction, QEvent::MouseButtonPress);
            pointer(item, fraction, QEvent::MouseButtonRelease);
        };
        auto *tools = root.findChild<QObject *>("tools");
        if (!tools) return false;
        const auto closeTools = [&] { QMetaObject::invokeMethod(tools, "close"); frame(); };
        if (!until("two audio tracks and an SRT sidecar", [&] {
            return player.audioTracks.size() == 2 && player.subtitleTracks.size() == 1;
        })) return false;
        auto *popup = tools->property("contentItem").value<QQuickItem *>();
        if (!popup) return false;
        const auto selectTrack = [&](const char *button, const QVariant &track) {
            click(item(button), .5);
            frame();
            const QString name = "track" + track.toMap()["trackId"].toString();
            // Repeater delegates belong to the visual tree, not the popup's QObject tree.
            auto pending = popup->childItems();
            while (!pending.isEmpty()) {
                auto *child = pending.takeLast();
                if (!child->isVisible()) continue;
                if (child->objectName() == name) {
                    click(child, .5);
                    return;
                }
                pending.append(child->childItems());
            }
            player.fail("Track missing from menu");
        };
        selectTrack("audioButton", player.audioTracks.last());
        player.setDelay(true, .1);
        player.setDelay(false, -.2);
        if (!until("audio selection and independent track timing", [&] {
            return player.audioTracks.size() == 2 && player.audioTracks.last().toMap()["selected"].toBool()
                && std::abs(player.audioDelay - .1) < .001 && std::abs(player.subtitleDelay + .2) < .001;
        })) return false;
        selectTrack("ccButton", player.subtitleTracks.first());
        if (!until("reselecting subtitles restores glyphs", [&] { return player.subtitles && whitePixels() > 70; })) return false;
        player.chooseTrack(false, 0);
        if (!until("subtitles off", [&] { return whitePixels() < 20; })) return false;
        click(item("volumeButton"), .5);
        if (!until("volume popover", [&] { return tools->property("visible").toBool() && tools->property("page") == "volume"; })) return false;
        click(popup->findChild<QQuickItem *>("volumeSlider"), .5);
        auto volumeIs = [&](int expected) {
            double actual = -1;
            return player.volume() == expected && mpv_get_property(player.handle(), "volume", MPV_FORMAT_DOUBLE, &actual) >= 0
                && std::abs(actual - expected) < .1;
        };
        if (!until("volume slider changes libmpv", [&] { return volumeIs(50); })) return false;
        auto *mute = popup->findChild<QQuickItem *>("mute");
        click(mute, .5);
        if (!until("mute", [&] { return volumeIs(0); })) return false;
        click(mute, .5);
        if (!until("unmute restores previous level", [&] { return volumeIs(50); })) return false;
        closeTools();
        click(item("back"), .5);
        if (!until("backward skip clamps to zero", [&] { return player.position < .2; })) return false;
        click(item("forward"), .5);
        if (!until("forward skip advances ten seconds", [&] { return std::abs(player.position - 10) < .2; })) return false;
        if (!until("numeric episode order, no subfolders", [&] {
            return player.episodes == QStringList{"Episode 2.mkv", "Episode 10.mkv"} && player.episode == 0;
        })) return false;
        click(item("episodesButton"), .5);
        if (!until("episodes sidebar", [&] { return item("episodeList")->isVisible(); })) return false;
        click(item("episodesButton"), .5);
        for (int width : {538, 537, 398, 397, 320, 800}) {
            window.resize(width, 546);
            if (!until("adaptive rail fits window", [&] {
                return rail->height() == (width < 538 ? 78 : 48) && item("more")->isVisible() == (width < 398)
                    && pip->isVisible() == (width >= 398) && timeline->width() >= 48
                    && timeline->mapToScene({timeline->width(), 0}).x() <= width;
            })) return false;
            if (width == 320) {
                click(item("more"), .5);
                if (!until("overflow menu opens", [&] { return tools->property("visible").toBool() && tools->property("page") == "more"; })) return false;
                closeTools();
            }
        }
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
        click(item("next"), .5);
        if (!until("next episode loads and clears timing", [&] {
            return player.episode == 1 && player.duration > 5 && player.audioDelay == 0 && player.subtitleDelay == 0
                && item("previous")->isEnabled() && !item("next")->isEnabled() && orientedVideo();
        })) return false;
        click(item("previous"), .5);
        return until("resume on reopen", [&] { return player.duration > 5 && std::abs(player.position-player.duration*.5) < .4; });
    };
    const bool success = test();
    gl.makeCurrent(&surface);
    window.setRenderTarget({});
    control.invalidate();
    return success ? 0 : 1;
}
