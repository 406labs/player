#include "Smoke.h"
#include "OpenSubtitlesChecks.h"
#include "ClipExport.h"
#include "Segments.h"
#include <QFile>
#include "SubtitleSync.h"
#include "Playback.h"
#include "History.h"
#include "Navigation.h"
#include "Preferences.h"
#include <QFileInfo>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QMouseEvent>
#include <QKeyEvent>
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
#include "PlaybackSoak.h"
#include "RenderBenchmark.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <QEventLoop>
#include <QTimer>

// An offscreen render control can't exercise native window destruction or
// competing swaps while the user switches Settings pages during playback.
int runPresentationSmoke(QQuickWindow &window, QQuickItem &root, Playback &player) {
    auto *settings = root.findChild<QQuickItem *>("settingsWindow");
    const char *pages[] = {"controllerSettings", "playbackSettings", "subtitleSettings",
                           "onlineSettings", "tvmazeSettings", "appearanceSettings"};
    auto *first = root.findChild<QQuickItem *>(pages[0]);
    if (!settings || !first || !first->window() || first->window() == &window) return 2;
    auto *dialog = first->window();
    window.showMaximized();
    int swaps = 0, paints = 0, clicks = 0, reopens = 0;
    qint64 last = 0, worst = 0;
    QElapsedTimer clock;
    clock.start();
    QEventLoop loop;
    QObject::connect(&window, &QQuickWindow::frameSwapped, &loop, [&] { ++swaps; }, Qt::QueuedConnection);
    QObject::connect(dialog, &QQuickWindow::frameSwapped, &loop, [&] { ++paints; }, Qt::QueuedConnection);
    QTimer step;
    QObject::connect(&step, &QTimer::timeout, &loop, [&] {
        if (!player.error.isEmpty() || clock.elapsed() > 48000) return loop.exit(2);
        if (!dialog->isVisible()) {
            ++reopens;
            QMetaObject::invokeMethod(settings, "open");
            return;
        }
        if (!dialog->isExposed() || player.position < .2) return;
        const auto now = clock.elapsed();
        if (last) worst = qMax(worst, now - last);
        last = now;
        if (clicks >= 120 && reopens >= 4 && paints >= 60 && swaps >= 60 && player.position > 5
            && player.paused && player.position >= player.duration - .1 && clicks % 24 == 12) {
            return loop.exit(worst < 1500 ? 0 : 2);
        }
        auto *item = root.findChild<QQuickItem *>(pages[clicks % std::size(pages)]);
        if (!item || !item->isVisible()) return loop.exit(2);
        const auto point = item->mapToScene(item->boundingRect().center());
        for (auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, point, point, dialog->mapToGlobal(point),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(dialog, &event);
        }
        if (!item->property("chosen").toBool()) return loop.exit(2);
        if (++clicks % 24 == 0) {
            DWORD handles = 0;
            GetProcessHandleCount(GetCurrentProcess(), &handles);
            qInfo() << clicks << "switches," << paints << "settings swaps," << swaps << "video swaps," << player.position << "time," << worst << "max gap," << handles << "handles";
            dialog->close();
        }
    });
    step.start(50);
    const int result = loop.exec();
    qInfo() << "Windows Settings" << clicks << "switches," << reopens << "reopens, max gap (ms)" << worst << player.error;
    if (result) qCritical("FAIL Windows Settings switching during playback");
    else qInfo("PASS Windows Settings switching during playback");
    return result;
}
#else

// Offscreen FBO tests never swap Wayland buffers. Drive both native windows on
// a private compositor and check that descriptors stay bounded across swaps.
int runPresentationSmoke(QQuickWindow &window, QQuickItem &root, Playback &player) {
    auto *settings = root.findChild<QQuickItem *>("settingsWindow");
    auto *subtitles = root.findChild<QQuickItem *>("subtitleSettings");
    auto *controller = root.findChild<QQuickItem *>("controllerSettings");
    if (!settings || !subtitles || !controller || !subtitles->window() || subtitles->window() == &window)
        return 2;
    settings->setProperty("page", 2);
    QDir descriptors("/proc/self/fd");
    if (!descriptors.exists()) return 2;
    int swaps = 0, hovers = 0;
    QObject receiver;
    QObject::connect(&window, &QQuickWindow::frameSwapped, &receiver, [&] { ++swaps; }, Qt::QueuedConnection);
    QElapsedTimer timer;
    timer.start();
    int baseline = -1;
    while (timer.elapsed() < 15000 && player.error.isEmpty()) {
        QCoreApplication::processEvents();
        auto *item = hovers % 2 ? controller : subtitles;
        auto *dialog = item->window();
        if (dialog->isExposed() && player.position > 0.5) {
            const auto point = item->mapToScene(item->boundingRect().center());
            QMouseEvent move(QEvent::MouseMove, point, point, dialog->mapToGlobal(point),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(dialog, &move);
            if (item->property("hovered").toBool()) ++hovers;
            if (baseline < 0) baseline = descriptors.entryList().size();
            if (player.position > 5 && swaps >= 60 && hovers >= 40) {
                descriptors.refresh(); // entryList() caches the initial /proc snapshot.
                const int growth = descriptors.entryList().size() - baseline;
                qInfo() << "Settings hovers" << hovers << "video swaps" << swaps << "descriptor growth" << growth;
                if (growth > 20) break;
                qInfo("PASS Wayland playback stays responsive with Settings hover and bounded descriptors");
                return 0;
            }
        }
        QThread::msleep(40);
    }
    qCritical() << "FAIL Wayland presentation" << player.error << player.position << swaps << hovers;
    return 2;
}
#endif

// Render the same QML scene and libmpv FBO as the interactive app, without mapping a window.
int runSmoke(QOpenGLContext &gl, QOffscreenSurface &surface, QQuickRenderControl &control,
             QQuickWindow &window, QQuickItem &root, Playback &player, const QString &output, int soakSeconds, int benchmark) {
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
            for (int x = video->width()/5; x < video->width()*4/5; ++x) {
                auto c = im.pixelColor(x,y);
                if (c.red()>200 && c.green()>200 && c.blue()>200) ++count;
            }
        return count;
    };
    auto test = [&] {
        History &history = player.history;
        const auto originalFile = QFileInfo(QCoreApplication::arguments().last()).canonicalFilePath();
        if (!until("playback and correctly oriented video pixels", [&] { return player.position > .1 && orientedVideo(); })) return false;
        char *hwdec = mpv_get_property_string(player.handle(), "hwdec-current");
        const QByteArray startingDecoder(hwdec);
        qInfo("Active video decoder backend: %s", hwdec ? hwdec : "unreported");
        mpv_free(hwdec);
        auto *timeline = item("timeline");
        auto *picture = item("previewImage");
        auto *pip = item("pipButton");
        auto *feedback = item("feedback");
        auto *bar = item("feedbackProgress");
        auto *toggle = root.findChild<QObject *>("togglePlayback");
        if (!timeline || !picture || !pip || !feedback || !bar || !toggle) return false;
        QFocusEvent focusIn(QEvent::FocusIn);
        QCoreApplication::sendEvent(&window, &focusIn);
        const auto keyPress = [&](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QKeyEvent press(QEvent::KeyPress, key, modifiers, key == Qt::Key_Space ? " " : "");
            QCoreApplication::sendEvent(&window, &press);
            QKeyEvent release(QEvent::KeyRelease, key, modifiers);
            QCoreApplication::sendEvent(&window, &release);
            return press.isAccepted();
        };
        if (!until("History releases keyboard focus on playback", [&] {
            return window.activeFocusItem() == video;
        })) return false;
        const auto card = [&](const QString &symbol, const QString &message, bool progress = false) {
            return feedback->isVisible() && feedback->property("symbol") == symbol &&
                feedback->property("message") == message && bar->isVisible() == progress;
        };
        // Mirror PlayerApp.runInteractionSmokeTest. A property notification on its own
        // must never produce a card, even if it changes the transport button.
        if (!until("noAutomaticPlaybackIndicator", [&] { return !feedback->isVisible(); })) return false;
        const auto resizeVideo = [&] {
            // Inspect the very first frame at each size. Waiting for another frame
            // can hide a single flash, and paused video may never get another one.
            for (int width : {801, 802, 803, 804, 863, 901, 725, 658, 539, 537, 538, 800}) {
                window.resize(width, 546);
                QCoreApplication::processEvents();
                if (!orientedVideo()) {
                    qCritical() << "FAIL video on first resize frame" << width << "paused" << player.paused;
                    if (!output.isEmpty()) target->toImage().save(output + ".resize-failed.png");
                    return false;
                }
            }
            qInfo("PASS first frame at every resize width while %s", player.paused ? "paused" : "playing");
            return true;
        };
        if (!resizeVideo()) return false;
        const auto mouse = [&](QPointF point, QEvent::Type type, Qt::MouseButtons buttons) {
            const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
            QMouseEvent event(type, point, point, window.mapToGlobal(point), button, buttons, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        };
        const auto pointer = [&](QQuickItem *item, qreal fraction, QEvent::Type type) {
            mouse(item->mapToScene({item->width()*fraction, item->height()/2}), type,
                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton);
        };
        const auto click = [&](QQuickItem *item, qreal fraction) {
            if (!item) { player.fail("Missing control"); return; }
            pointer(item, fraction, QEvent::MouseButtonPress);
            pointer(item, fraction, QEvent::MouseButtonRelease);
        };
        const auto previewVisible = [&] {
            if (!picture->isVisible() || picture->height() < 30) return false;
            const auto im = capture();
            const auto top = im.pixelColor(picture->mapToScene({picture->width()/2, picture->height()/4}).toPoint());
            const auto bottom = im.pixelColor(picture->mapToScene({picture->width()/2, picture->height()*3/4}).toPoint());
            return top.red() > top.blue()+80 && bottom.blue() > bottom.red()+80;
        };
        const auto previewReady = [&] {
            const double target = timeline->property("hoverSeconds").toDouble();
            return player.previewUsec == qRound64(target * 1000000.) &&
                !player.previewApproximate && previewVisible();
        };
        const double beforeHover = player.position;
        int motion = 0;
        if (!until("moving hover shows thumbnail pixels while playing", [&] {
            pointer(timeline, ++motion % 2 ? .25 : .65, QEvent::MouseMove);
            return !player.paused && player.position > beforeHover + .08 && previewVisible();
        })) return false;
        pointer(timeline, .42, QEvent::MouseMove);
        if (!until("live preview catches up with final hover", [&] {
            return previewReady() && !player.paused;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".hover.png");
        pointer(video, .7, QEvent::MouseMove);
        if (!until("leaving timeline clears preview", [&] { return player.preview.isEmpty() && !picture->isVisible(); })) return false;
#include "SeekChecks.inc"
        click(item("play"), .5);
        if (!until("pauseIndicator from transport", [&] {
            return player.paused && card("pause", "Paused") && feedback->position() == QPointF(28,28)
                && feedback->width() < 220 && item("play")->property("symbol") == "play";
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".paused.png");
        const auto space = [&] { return keyPress(Qt::Key_Space); };
        const double pausedAt = player.position;
        if (!space() || !until("playIndicator from Space", [&] {
            return !player.paused && player.position > pausedAt + .05 && card("play", "Playing");
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".playing.png");
        if (!space() || !space() || !space() || !until("rapid toggles end paused", [&] {
            int paused = 0;
            return player.paused && card("pause", "Paused")
                && mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &paused) >= 0 && paused;
        })) return false;
        QElapsedTimer elapsed;
        elapsed.start();
        if (!until("pause card remains visible before replacement", [&] {
            return elapsed.elapsed() >= 900 && card("pause", "Paused");
        })) return false;
        player.setVolume(45);
        elapsed.restart();
        if (!until("latestIndicatorOutlivesPreviousTimer", [&] {
            return elapsed.elapsed() >= 800 && card("volume", "Volume 45%", true);
        })) return false;
        if (!until("indicatorDismissedWhilePaused", [&] { return player.paused && !feedback->isVisible(); })) return false;
        if (elapsed.elapsed() < 1400 || elapsed.elapsed() > 2500) {
            qCritical() << "Unexpected card lifetime (ms)" << elapsed.elapsed();
            return false;
        }
        player.seek(4);
        if (!until("exact seek with feedback", [&] {
            return std::abs(player.position - 4.) < .2 && card("skipForward", "0:04 / 0:12", true);
        })) return false;
        if (!until("visible subtitle glyphs", [&] { return whitePixels() > 70; })) return false;
        if (!output.isEmpty() && !capture().save(output)) { qCritical("Could not save capture"); return false; }
        {
            auto *sync = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
            if (!sync) return false;
            QMetaObject::invokeMethod(&root, "openSync", Q_ARG(QVariant, true));
            if (!until("visual sync loads selected text track", [&] {
                return item("syncPane")->isVisible() && !sync->rows().isEmpty();
            })) return false;
            if (!until("visual sync decodes the selected audio waveform", [&] {
                return sync->peaks(0, 12, 120).size() == 120;
            })) return false;
            sync->select(0);
            auto *plot = item("subtitleTimeline");
            if (!plot) return false;
            plot->forceActiveFocus();
            const auto before = player.position;
            if (!keyPress(Qt::Key_Right) || !until("focused waveform adjusts the whole track without seeking", [&] {
                return std::abs(player.timing().offset - .1) < .001 && std::abs(player.position - before) < .1;
            })) return false;
            sync->undo();
            if (!keyPress(Qt::Key_Left, Qt::ControlModifier | Qt::ShiftModifier)
                || !until("fine adjustment from selected subtitle leaves global timing unchanged", [&] {
                    return std::abs(player.timing().shift(.1) + .01) < .001 && std::abs(player.timing().offset) < .001;
                })) return false;
            sync->undo();
            sync->shift(.3, true);
            if (!until("scoped correction keeps original track selected", [&] {
                return player.timing().shift(.1) > .29 && player.subtitleTracks.size() == 1 &&
                    player.subtitleTracks.first().toMap()["selected"].toBool() && whitePixels() > 70;
            })) {
                qCritical() << "FAIL scoped timing" << sync->status() << player.timing().shift(.1)
                            << player.subtitleTracks.size() << whitePixels();
                return false;
            }
            if (!output.isEmpty()) capture().save(output + ".sync.png");
            sync->undo();
            if (!until("undo restores original cues", [&] { return player.timing().shifts.empty(); })) return false;
            QMetaObject::invokeMethod(item("syncPane"), "close");
            frame();
        }
        {
            auto &clips = *qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
#include "ClipChecks.inc"
        }
        player.toggleSubtitles();
        if (!until("subtitle toggle removes glyphs", [&] { return !player.subtitles && whitePixels() < 20; })) return false;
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
        if (!until("audioTrackIndicator", [&] {
            return card("audio", "Audio 2/2 · " + player.audioTracks.last().toMap()["label"].toString());
        })) return false;
        player.setDelay(true, .1);
        if (!until("audioSyncIndicator", [&] { return card("audio", "Audio +0.10 s"); })) return false;
        player.setDelay(false, -.2);
        if (!until("subtitleSyncIndicator", [&] { return card("cc", "Subtitles -0.20 s"); })) return false;
        if (!until("audio selection and independent track timing", [&] {
            return player.audioTracks.size() == 2 && player.audioTracks.last().toMap()["selected"].toBool()
                && std::abs(player.audioDelay - .1) < .001 && std::abs(player.subtitleDelay + .2) < .001;
        })) return false;
        const auto timing = [&](const char *property, double expected) {
            double value = 0;
            return mpv_get_property(player.handle(), property, MPV_FORMAT_DOUBLE, &value) >= 0 &&
                std::abs(value - expected) < .001;
        };
        player.chooseTrack(true, player.audioTracks.first().toMap()["trackId"].toInt());
        if (!until("switching audio resets only audio timing", [&] {
            return timing("audio-delay", 0) && timing("sub-delay", -.2);
        })) return false;
        player.chooseTrack(true, player.audioTracks.last().toMap()["trackId"].toInt());
        if (!until("switching back restores audio timing", [&] { return timing("audio-delay", .1); })) return false;
        selectTrack("ccButton", player.subtitleTracks.first());
        if (!until("subtitleTrackIndicator and visible glyphs", [&] {
            return player.subtitles && whitePixels() > 70 &&
                card("cc", "Subtitles 1/1 · " + player.subtitleTracks.first().toMap()["label"].toString());
        })) return false;
        player.cycleTrack(false);
        if (!until("subtitles off", [&] { return whitePixels() < 20 && card("cc", "Subtitles off"); })) return false;
        click(item("volumeButton"), .5);
        if (!until("volume popover", [&] { return tools->property("visible").toBool() && tools->property("page") == "volume"; })) return false;
        click(popup->findChild<QQuickItem *>("volumeSlider"), .5);
        auto volumeIs = [&](int expected) {
            double actual = -1;
            return player.volume() == expected && mpv_get_property(player.handle(), "volume", MPV_FORMAT_DOUBLE, &actual) >= 0
                && std::abs(actual - expected) < .1;
        };
        if (!until("volume slider changes libmpv", [&] { return volumeIs(50); })) return false;
        auto *thumb = popup->findChild<QQuickItem *>("volumeThumb");
        if (!until("compact volume thumb and upper-left feedback", [&] {
            return thumb && thumb->size() == QSizeF(12,12) && feedback->isVisible()
                && feedback->position() == QPointF(28,28) && feedback->property("symbol") == "volume"
                && feedback->property("progress").toDouble() == .5;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".volume.png");
        auto *mute = popup->findChild<QQuickItem *>("mute");
        click(mute, .5);
        if (!until("muteIndicator retains zero progress", [&] {
            return volumeIs(0) && card("muted", "Muted", true) && feedback->property("progress").toDouble() == 0;
        })) return false;
        click(mute, .5);
        if (!until("unmute restores previous level", [&] { return volumeIs(50); })) return false;
        closeTools();
        if (!keyPress(Qt::Key_Up) || !until("Up raises volume after closing popover", [&] { return volumeIs(55); })) return false;
        if (!keyPress(Qt::Key_Down) || !until("Down lowers volume", [&] { return volumeIs(50); })) return false;

        // Read the five-bit frame counter drawn by smoke.sh. A whole-second
        // cache key, a stale image or a one-frame seek error changes the code.
        const auto frameCode = [&](QQuickItem *surface) {
            const auto im = capture();
            int code = 0;
            for (int bit = 0; bit < 5; ++bit) {
                const auto point = surface->mapToScene({surface->width() * (376 + 48 * bit) / 640, surface->height() / 4});
                if (im.pixelColor(point.toPoint()).green() > 128) code |= 1 << bit;
            }
            return code;
        };
        int previousCode = -1;
        for (double fraction : {.44, .48, .44}) {
            pointer(timeline, fraction, QEvent::MouseMove);
            if (!until("settled preview at fractional timestamp", previewReady)) return false;
            const int expected = frameCode(picture);
            click(timeline, fraction);
            if (!until("paused click matches the preview frame within the same second", [&] {
                return player.paused && player.position >= 5 && player.position < 6 &&
                    expected != previousCode && frameCode(video) == expected;
            })) return false;
            previousCode = expected;
        }
        pointer(video, .7, QEvent::MouseMove);
        click(item("back"), .5);
        if (!until("backward skip clamps to zero and shows feedback", [&] {
            return player.position < .2 && feedback->isVisible() && feedback->property("symbol") == "skipBack"
                && feedback->property("progress").toDouble() == 0;
        })) return false;
        click(item("forward"), .5);
        if (!until("forward skip advances ten seconds and shows destination", [&] {
            return std::abs(player.position - 10) < .2 && feedback->isVisible()
                && feedback->property("symbol") == "skipForward" && feedback->property("message") == "0:10 / 0:12";
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".seek.png");
        if (!until("numeric episode order, no subfolders", [&] {
            return player.episodes == QStringList{"Episode 2.mkv", "Episode 10.mkv"} && player.episode == 0;
        })) return false;
        click(item("episodesButton"), .5);
        if (!until("episodes sidebar clears stale feedback", [&] {
            return item("episodeList")->isVisible() && !feedback->isVisible();
        })) return false;
        for (const auto size : {QSize(320,200), QSize(398,255), QSize(800,546)}) {
            window.resize(size);
            if (!until("episode header fits beside its actions and a row stays visible", [&] {
                auto *heading = item("episodesTitle");
                auto *actions = item("episodeActions");
                return heading && actions && heading->isVisible() && heading->width() >= heading->implicitWidth()
                    && heading->x() + heading->width() + 8 <= actions->x()
                    && actions->x() + actions->width() <= actions->parentItem()->width()
                    && item("episodeList")->height() >= 52;
            })) return false;
        }
        if (!output.isEmpty()) capture().save(output + ".episodes.png");
        auto *search = item("episodeSearch");
        search->forceActiveFocus();
        keyPress(Qt::Key_Space);
        keyPress(Qt::Key_Left);
        if (!until("visible episode search keeps Space and Left", [&] {
            return search->property("text") == " " && search->property("cursorPosition") == 0 &&
                player.paused && std::abs(player.position - 10) < .2;
        })) return false;
        search->setProperty("text", "");
        click(video, .8);
        if (!until("outside click dismisses episodes and restores playback focus", [&] {
            return !item("episodeList")->isVisible() && window.activeFocusItem() == video;
        })) return false;
        if (!resizeVideo()) return false;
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
        if (!until("paused hover shows cached preview", previewReady)) return false;
        click(timeline, .5);
        if (!until("timeline click seeks backward with feedback", [&] {
            return std::abs(player.position-player.duration*.5) < .4 && card("skipBack", "0:06 / 0:12", true);
        })) return false;
        pointer(pip, .5, QEvent::MouseMove);
        click(pip, .5);
        if (!until("compact video and floating window flag", [&] {
            return root.property("compact").toBool() && window.size() == QSize(400,225) &&
                window.flags().testFlag(Qt::FramelessWindowHint) &&
                window.flags().testFlag(Qt::WindowStaysOnTopHint) && orientedVideo();
        })) return false;
        click(item("play"), .5);
        if (!until("PiP play uses compact card", [&] {
            return !player.paused && card("play", "Playing") && feedback->position() == QPointF(10,48)
                && feedback->height() < 40;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".pip.png");
        click(item("play"), .5);
        if (!until("PiP pause uses compact card", [&] { return player.paused && card("pause", "Paused"); })) return false;
        const auto hiddenControls = [&] { return !rail->isVisible() && !rail->isEnabled() && rail->opacity() == 0; };
        const auto shownControls = [&] { return rail->isVisible() && rail->isEnabled() && rail->opacity() == 1; };
        pointer(item("play"), .5, QEvent::MouseMove);
        if (!until("paused PiP hides controls under a stationary cursor", hiddenControls)) return false;
        pointer(video, .4, QEvent::MouseMove);
        if (!until("PiP movement reveals controls", shownControls)) return false;
        QElapsedTimer idleTime;
        idleTime.start();
        if (!until("controls stay up before the idle deadline", [&] {
            return idleTime.elapsed() > 1750 && shownControls();
        })) return false;
        pointer(video, .6, QEvent::MouseMove);
        idleTime.restart();
        if (!until("movement extends PiP visibility past the original deadline", [&] {
            return idleTime.elapsed() > 1750 && shownControls();
        })) return false;
        if (!until("PiP hides again after three seconds", [&] {
            return hiddenControls() && idleTime.elapsed() >= 2900 && idleTime.elapsed() < 4400;
        })) return false;
        pointer(video, .3, QEvent::MouseMove);
        if (!until("PiP controls can be revealed again", shownControls)) return false;
        const auto drag = [&](QPointF start, QPointF delta) {
            mouse(start, QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(start + delta, QEvent::MouseMove, Qt::LeftButton);
            mouse(start + delta, QEvent::MouseButtonRelease, Qt::NoButton);
        };
        const auto original = window.position();
        drag({130,80}, {-74,62});
        const bool wayland = QGuiApplication::platformName().startsWith("wayland");
        if (!wayland && !until("PiP video drag moves window", [&] {
            return window.position() == original + QPoint(-74,62);
        })) return false;
        if (!wayland) {
            drag({130,80}, {64,-52});
            if (!until("PiP snaps near a screen corner", [&] { return window.position() == original; })) return false;
        }
        drag({397,222}, {52,18});
        if (!until("PiP corner drag keeps video aspect", [&] { return window.size() == QSize(452,254) && orientedVideo(); })) return false;
        drag({2,100}, {200,0});
        if (!until("PiP edge drag respects minimum", [&] { return window.width() == window.minimumWidth(); })) return false;
        const auto savedSize = window.size();
        click(pip, .5);
        if (!until("restored window geometry", [&] { return !root.property("compact").toBool() && window.size() == QSize(800,546) && orientedVideo(); })) return false;
        window.setWindowState(Qt::WindowMaximized);
        click(pip, .5);
        if (!until("PiP leaves maximized state", [&] {
            return window.windowState() == Qt::WindowNoState && window.size() == savedSize;
        })) return false;
        click(pip, .5);
        if (!until("PiP restores maximized state", [&] { return window.windowState() == Qt::WindowMaximized; })) return false;
        window.setWindowState(Qt::WindowNoState);
        auto *full = root.findChild<QQuickItem *>("fullButton");
        if (!full) return false;
        click(full, .5);
        if (!until("fullscreen state", [&] { return root.property("fullscreen").toBool() && shownControls(); })) return false;
        if (!space() || !until("indicatorAvailableInFullscreen", [&] {
            return !player.paused && card("play", "Playing") && feedback->position() == QPointF(28,28);
        })) return false;
        pointer(timeline, .65, QEvent::MouseMove);
        if (!until("fullscreen playback hides controls and the stationary preview", [&] {
            return hiddenControls() && !picture->isVisible() && !player.paused;
        })) return false;
        if (!space() || !until("pause feedback leaves fullscreen controls hidden", [&] {
            return player.paused && card("pause", "Paused") && hiddenControls();
        })) return false;
        pointer(video, .5, QEvent::MouseMove);
        if (!until("fullscreen movement restores controls", shownControls)) return false;
        click(full, .5);
        if (!until("exit fullscreen", [&] { return window.windowState() == Qt::WindowNoState && shownControls(); })) return false;
        player.seek(6);
        if (!until("seek before episode switch", [&] { return std::abs(player.position - 6.) < .2; })) return false;
#include "NavigationChecks.inc"
        click(item("next"), .5);
        if (!until("nextFileIndicator", [&] { return card("next", "2/2 · Episode 10.mkv"); })) return false;
        if (!until("next episode advances after paused switch and clears timing", [&] {
            return player.episode == 1 && player.position > .08 && !player.paused && player.audioDelay == 0 && player.subtitleDelay == 0
                && item("previous")->isEnabled() && !item("next")->isEnabled() && orientedVideo();
        })) return false;
        player.stepEpisode(1);
        if (!until("last file boundary", [&] { return card("next", "Last file in this folder"); })) return false;
        click(item("previous"), .5);
        if (!until("previousFileIndicator", [&] { return card("previous", "1/2 · Episode 2.mkv"); })) return false;
        if (!until("reopen restores position, bookmarks, audio, timing and captions off", [&] {
            return player.duration > 5 && std::abs(player.position-player.duration*.5) < .4
                && player.navigation.bookmarks().size() == 2 && player.audioTracks.size() == 2
                && player.audioTracks.last().toMap()["selected"].toBool() && timing("audio-delay", .1)
                && !player.subtitleTracks.isEmpty() && !player.subtitleTracks.first().toMap()["selected"].toBool();
        })) return false;
        player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
        if (!until("subtitle timing retained while off across files", [&] { return timing("sub-delay", -.2); })) return false;
        player.togglePause();
        player.seek(9);
        if (!until("pause near end is not EOF", [&] {
            return player.paused && player.nextFile.isEmpty() && std::abs(player.position - 9) < .2;
        })) return false;
        player.openEpisode(1);
        if (!until("direct open clears feedback", [&] {
            return player.episode == 1 && player.duration > 5 && !feedback->isVisible();
        })) return false;
        auto *checkpoint = player.findChild<QTimer *>("progressCheckpoint");
        if (!checkpoint) return false;
        player.openEpisode(0);
        if (checkpoint->isActive()) { qCritical("FAIL previous file checkpoint still active"); return false; }
        if (!until("reopening starts a new progress checkpoint interval", [&] {
            return player.loaded && checkpoint->remainingTime() > 12000;
        })) return false;
        if (!until("final five seconds restart at zero and retain watched record", [&] {
            return player.episode == 0 && player.position > .05 && player.position < 2 && !player.paused &&
                PlaybackStore().load(originalFile).watched();
        })) return false;
        const char *nearEnd[] = {"seek", "11.7", "absolute+exact", nullptr};
        int resume = 0;
        const auto finish = [&] {
            return mpv_command(player.handle(), nearEnd) >= 0 &&
                mpv_set_property(player.handle(), "pause", MPV_FORMAT_FLAG, &resume) >= 0;
        };
        auto *prompt = root.findChild<QObject *>("nextPrompt");
        if (!finish() || !until("first EOF pins slider and prompts for next file", [&] {
            return player.paused && player.position == player.duration && timeline->property("position").toDouble() == 1 &&
                player.nextFile == "Episode 10.mkv" && prompt && prompt->property("visible").toBool();
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".prompt.png");
        player.seek(10);
        player.respondToNext(true, true);
        if (!until("seeking invalidates prompt and stale remembered decision", [&] {
            return player.nextFile.isEmpty() && !prompt->property("visible").toBool() && player.episode == 0 &&
                player.policy() == "ask" && std::abs(player.position - 10) < .2;
        })) return false;
        player.togglePause();
        if (!until("reaching EOF again prompts again", [&] { return !player.nextFile.isEmpty(); })) return false;
        player.stepEpisode(-1);
        if (!until("previous at folder start preserves prompt", [&] {
            return !player.nextFile.isEmpty() && card("previous", "First file in this folder");
        })) return false;
        player.stepEpisode(1);
        if (!until("next at EOF clears prompt and starts new clock", [&] {
            return player.episode == 1 && player.nextFile.isEmpty() && player.position > .1 && !player.paused;
        })) return false;
        if (!finish()) return false;
        if (!until("automatic EOF pause stays silent", [&] {
            int eof = 0;
            return player.paused && player.position == player.duration && !feedback->isVisible() &&
                mpv_get_property(player.handle(), "eof-reached", MPV_FORMAT_FLAG, &eof) >= 0 && eof;
        })) return false;
        click(item("play"), .5);
        if (!until("replay starts at zero with only the play card", [&] {
            return !player.paused && player.position > .05 && player.position < 2 && card("play", "Playing");
        })) return false;
#include "PreferencesChecks.inc"
#include "OnlineChecks.inc"
        auto *help = root.findChild<QObject *>("shortcutsPopup");
        if (!help || !QMetaObject::invokeMethod(help, "open") ||
            !until("shortcut help opens and blocks playback keys", [&] {
                return help->property("visible").toBool() && !toggle->property("enabled").toBool();
            })) return false;
        QMetaObject::invokeMethod(help, "close");
#include "HistoryChecks.inc"
        player.open(originalFile);
        if (!until("video from home", [&] { return player.loaded && player.hasVideo && player.episode == 0; })) return false;
        click(pip, .5);
        if (!until("enter PiP before audio", [&] { return root.property("compact").toBool(); })) return false;
        player.open(QFileInfo(originalFile).dir().filePath("Season 2/Audio only.m4a"));
        if (!until("audio exits PiP and disables video actions", [&] {
            return player.loaded && !player.hasVideo && !pip->isEnabled() && !root.property("compact").toBool() &&
                player.position > .1 && window.size() == QSize(800,546);
        })) return false;
        auto *shell = qmlContext(&root)->contextProperty("shell").value<QObject *>();
        QMetaObject::invokeMethod(shell, "togglePip");
        player.requestPreview(2);
        if (!until("audio rejects PiP and preview", [&] { return !root.property("compact").toBool() && player.preview.isEmpty(); })) return false;
        player.setPolicy("history");
        if (!finish() || !until("history policy returns home on completion", [&] { return item("historyHome")->isVisible(); })) return false;
        player.setPolicy("always");
        player.open(originalFile);
        if (!until("play before automatic handoff", [&] { return player.loaded && player.episode == 0; })) return false;
        if (!finish() || !until("always policy advances without a prompt", [&] {
            return player.episode == 1 && !player.paused && player.position > .1 && player.nextFile.isEmpty();
        })) return false;
        player.setPolicy("never");
        player.openEpisode(0);
        if (!until("play before never policy", [&] { return player.loaded && player.episode == 0; })) return false;
        if (!finish() || !until("never policy holds the completed file", [&] {
            return player.paused && player.position == player.duration && player.episode == 0 && player.nextFile.isEmpty();
        })) return false;
        auto *segments = qobject_cast<Segments *>(qmlContext(&root)->contextProperty("segments").value<QObject *>());
        if (!segments) return false;
        player.open(QFileInfo(originalFile).dir().filePath("Season 2/Intro.mkv"));
        if (!until("authored opening offers a skip button", [&] {
            return player.loaded && !player.paused && segments->active() == 1 && item("skipSegment")->isVisible();
        })) return false;
        segments->toggle(1);
        if (!until("dismissing intro removes the offer", [&] { return segments->ranges().isEmpty(); })) return false;
        segments->toggle(1);
        segments->setProperty("autoIntro", true);
        if (!until("automatic intro skip lands in the main chapter", [&] {
            return player.position >= 9.95 && !player.paused && segments->active() == 0;
        })) return false;
        player.seek(1.);
        return until("seeking back allows watching the intro", [&] {
            return player.position > 1.15 && player.position < 2 && segments->active() == 1;
        });
    };
    VideoSurface::Counters counters;
    bool success;
    if (benchmark) {
        auto *surfaceItem = qobject_cast<VideoSurface *>(video);
        if (!surfaceItem) { control.invalidate(); return 2; }
        surfaceItem->counters = &counters;
        success = runRenderBenchmark(window, control, player, counters, frame, benchmark);
        surfaceItem->counters = nullptr;
    } else if (soakSeconds) success = runPlaybackSoak(window, root, player, soakSeconds, frame, orientedVideo);
    else success = test();
    gl.makeCurrent(&surface);
    window.setRenderTarget({});
    control.invalidate();
    return success ? 0 : 1;
}
