#include "Smoke.h"
#include "SmokeHelpers.h"
#include "DesktopMedia.h"
#include "DriveStream.h"
#include "DesktopMenus.h"
#include "AppIcon.h"
#include "OnlineSubtitlesChecks.h"
#include "LineSearch.h"
#include "OpenSubtitles.h"
#include "LocalTranscription.h"
#include "SubtitleBatch.h"
#include "SubtitleCreation.h"
#include "MediaExtraction.h"
#include "ClipExport.h"
#include "Segments.h"
#include "StuckProgram.h"
#include "FinderTracking.h"
#include <QFile>
#include "SubtitleSync.h"
#include "PictureTaker.h"
#include "Playback.h"
#include "History.h"
#include "Navigation.h"
#include "TVmaze.h"
#include "Preferences.h"
#include "ReleaseNotes.h"
#ifdef Q_OS_MACOS
#include "macos/MenuChecks.h"
#include <QAccessible>
#include <QApplication>
#include <QMenu>
#endif
#include <QFileInfo>
#include <QAnimationDriver>
#include <QPointer>
#include <QQmlComponent>
#include <QAccessible>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QProcess>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QGuiApplication>
#include <QCursor>
#include <QRegularExpression>
#include <QIcon>
#include <QJSValue>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <QMouseEvent>
#include <QMap>
#include <QMimeData>
#include <QWheelEvent>
#include <QPointingDevice>
#include <QKeyEvent>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlProperty>
#include <QQmlPropertyMap>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QQuickItem>
#include <QScopeGuard>
#include <QScreen>
#include <QSemaphore>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QtMath>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mpv/stream_cb.h>
#include <mutex>
#include <thread>
#include "PlaybackSoak.h"
#include "RenderBenchmark.h"
#ifdef Q_OS_MACOS
#include "macos/Dock.h"
#endif

// Counts openings in which mpv waited for somebody to take its picture. It gives up after 200 ms, and says so.
class GivenUp {
public:
    explicit GivenUp(const Playback &player) : client(mpv_create_weak_client(player.videoHandle(), nullptr), mpv_destroy) {
        if (client) mpv_request_log_messages(client.get(), "v");
    }
    // Whether it did since the last time.
    bool again() {
        bool found = false;
        while (client) {
            const auto *event = mpv_wait_event(client.get(), 0);
            if (event->event_id == MPV_EVENT_NONE) break;
            if (event->event_id == MPV_EVENT_LOG_MESSAGE && std::strstr(static_cast<mpv_event_log_message *>(event->data)->text, "not being called or stuck"))
                found = true;
        }
        return found;
    }

private:
    std::unique_ptr<mpv_handle, decltype(&mpv_destroy)> client;
};

// In a window, Qt can draw in a thread of its own, unlike in the other checks. Opens the video there again and again, also
// while the window is hidden and draws nothing.
// Asks mpv what Player asks it after a jump.
struct PlaybackProbe {
    static void askIfEnded(Playback &player) { player.askIfEnded(*player.active); }
    static void askForPosition(Playback &player) { player.askForPosition(); }
    // The answer to this is an error, as if mpv had no time.
    static void askForNoTime(Playback &player) {
        mpv_get_property_async(player.handle(), Playback::positionReply | uint64_t(player.seekNumber) << Playback::seekShift, "no-time", MPV_FORMAT_DOUBLE);
    }
    // Player knows of the end, and not yet where the jump landed.
    static bool waitsForLanding(const Playback &player) { return player.atEnd() && player.unproven; }
};
static bool opensInWindow(QQuickWindow &window, Playback &player) {
    if (!PictureTaker::running) {
        qInfo("SKIP opening in a window, because the graphics card draws the video");
        return true;
    }
    // That thread can still be busy with them after this.
    static std::atomic<bool> drawn, apart;
    const auto connection = QObject::connect(&window, &QQuickWindow::beforeRendering, &window, [own = QThread::currentThread()] {
        drawn = true;
        apart = QThread::currentThread() != own;
    }, Qt::DirectConnection);
    const auto disconnect = qScopeGuard([&] { QObject::disconnect(connection); });
    const auto path = player.path();
    GivenUp givenUp(player);
    int openings = 0, slow = 0;
    for (const auto &[place, shown] : {std::pair(2., true), {4., true}, {1., true}, {3., true}, {5., false}, {2., false}, {4., false}, {1., true}}) {
        window.setVisible(shown);
        givenUp.again();
        drawn = false;
        player.showHistory();
        player.openAt(path, place);
        QElapsedTimer clock;
        clock.start();
        while (!(player.loaded && !player.paused && player.position > place + .2 && (drawn || !shown))) {
            if (clock.elapsed() > 5000 || !player.error.isEmpty()) {
                qCritical() << "FAIL a video opens in a window" << place << "shown" << shown << "drawn" << drawn << player.loaded << player.position << player.error;
                return false;
            }
            QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents, 10);
        }
        ++openings;
        slow += givenUp.again();
    }
    const bool right = slow * 4 <= openings;
    (right ? qInfo() : qCritical()) << (right ? "PASS" : "FAIL") << "software video opens without waiting for the window, shown or hidden. mpv gave up in" << slow << "of"
            << openings << "openings. Qt draws in" << (apart ? "a thread of its own" : "the window's thread");
    return right;
}
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <QEventLoop>

// An offscreen render control can't exercise native swaps while the user
// switches Settings pages over the playing video.
int runPresentationSmoke(QQuickWindow &window, QQuickItem &root, Playback &player) {
    auto *settings = root.findChild<QQuickItem *>("settingsWindow");
    const char *pages[] = {"controllerSettings", "videoSettings", "audioSettings",
                           "subtitleSettings", "onlineSettings", "tvmazeSettings", "appearanceSettings"};
    auto *first = root.findChild<QQuickItem *>(pages[0]);
    if (!settings || !first || first->window() != &window) return 2;
    window.showMaximized();
    int swaps = 0, clicks = 0, reopens = 0;
    qint64 last = 0, worst = 0;
    QElapsedTimer clock;
    clock.start();
    QEventLoop loop;
    QObject::connect(&window, &QQuickWindow::frameSwapped, &loop, [&] { ++swaps; }, Qt::QueuedConnection);
    QTimer step;
    QObject::connect(&step, &QTimer::timeout, &loop, [&] {
        if (!player.error.isEmpty() || clock.elapsed() > 48000) return loop.exit(2);
        if (!settings->isVisible()) {
            ++reopens;
            QMetaObject::invokeMethod(settings, "open");
            return;
        }
        if (!window.isExposed() || player.position < .2) return;
        const auto now = clock.elapsed();
        if (last) worst = qMax(worst, now - last);
        last = now;
        if (clicks >= 120 && reopens >= 4 && swaps >= 60 && player.position > 5
            && player.paused && player.position >= player.duration - .1 && clicks % 24 == 12) {
            return loop.exit(worst < 1500 ? 0 : 2);
        }
        auto *item = root.findChild<QQuickItem *>(pages[clicks % std::size(pages)]);
        if (!item || !item->isVisible()) return loop.exit(2);
        const auto point = item->mapToScene(item->boundingRect().center());
        for (auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, point, point, window.mapToGlobal(point),
                              type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &event);
        }
        if (!item->property("chosen").toBool()) return loop.exit(2);
        if (++clicks % 24 == 0) {
            DWORD handles = 0;
            GetProcessHandleCount(GetCurrentProcess(), &handles);
            qInfo() << clicks << "switches," << swaps << "swaps," << player.position << "time," << worst << "max gap," << handles << "handles";
            QMetaObject::invokeMethod(settings, "close");
        }
    });
    step.start(50);
    const int result = loop.exec();
    qInfo() << "Windows Settings" << clicks << "switches," << reopens << "reopens, max gap (ms)" << worst << player.error;
    if (result) qCritical() << "FAIL Windows Settings switching during playback, exposed" << window.isExposed() << "opening" << player.opening()
                            << "file" << !player.path().isEmpty() << "loaded" << player.loaded << "paused" << player.paused
                            << "position" << player.position << "swaps" << swaps;
    else qInfo("PASS Windows Settings switching during playback");
    if (!result && !opensInWindow(window, player)) return 2;
    return result;
}
#else

// Offscreen FBO tests never swap Wayland buffers. Drive the native window on
// a private compositor and check that descriptors stay bounded across swaps.
int runPresentationSmoke(QQuickWindow &window, QQuickItem &root, Playback &player) {
    auto *settings = root.findChild<QQuickItem *>("settingsWindow");
    auto *subtitles = root.findChild<QQuickItem *>("subtitleSettings");
    auto *controller = root.findChild<QQuickItem *>("controllerSettings");
    if (!settings || !subtitles || !controller || subtitles->window() != &window) return 2;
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
        if (window.isExposed() && player.position > 0.5) {
            const auto point = item->mapToScene(item->boundingRect().center());
            QMouseEvent move(QEvent::MouseMove, point, point, window.mapToGlobal(point),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&window, &move);
            if (item->property("hovered").toBool()) ++hovers;
            if (baseline < 0) baseline = descriptors.entryList().size();
            if (player.position > 5 && swaps >= 60 && hovers >= 40) {
                descriptors.refresh(); // entryList() caches the initial /proc snapshot.
                const int growth = descriptors.entryList().size() - baseline;
                qInfo() << "Settings hovers" << hovers << "video swaps" << swaps << "descriptor growth" << growth;
                if (growth > 20) break;
                qInfo("PASS Wayland playback stays responsive with Settings hover and bounded descriptors");
                return opensInWindow(window, player) ? 0 : 2;
            }
        }
        QThread::msleep(40);
    }
    qCritical() << "FAIL Wayland presentation" << player.error << player.position << swaps << hovers;
    return 2;
}
#endif

// Adds a subtitle file, and says whether that worked.
static bool addsSubtitles(Playback &player, const QString &path) {
    bool added = false;
    player.addSubtitles(path, [&added](bool done) { added = done; });
    return added;
}

// Stand in for an online check while headless runs keep the real updater offline.
struct SmokeUpdater final : QQmlPropertyMap {
    explicit SmokeUpdater(QObject *updater) : QQmlPropertyMap(this, nullptr) {
        for (const auto *name : {"version", "beta", "automatic", "progress", "available", "notes", "status", "checking"})
            insert(name, updater->property(name));
    }
};

// Render the same QML scene and libmpv FBO as the interactive app, without mapping a window.
int runSmoke(QOpenGLContext &gl, QOffscreenSurface &surface, QQuickRenderControl &control,
             QQuickWindow &window, QQuickItem &root, Playback &player, const QString &output, int soakSeconds, int benchmark) {
    if (!control.initialize()) { qCritical("Cannot initialize the Qt Quick renderer"); return 2; }
    // A busy computer can take longer than people should wait, and most checks expect a file to open at once.
    DriveQuestion::patience = 10000;
    // An unmapped window gets no native resize event. Give Qt's popup overlay
    // the same bounds as the rendered scene so it can place and flip menus.
    auto *content = window.contentItem();
    content->setSize(window.size());
    QObject::connect(&window, &QWindow::widthChanged, content, &QQuickItem::setWidth);
    QObject::connect(&window, &QWindow::heightChanged, content, &QQuickItem::setHeight);
    auto item = [&](const char *name) { return root.findChild<QQuickItem *>(name); };
    // ListView and Repeater delegates belong to the visual tree.
    const auto visualChild = [](QQuickItem *parent, const char *name) -> QQuickItem * {
        auto pending = parent->childItems();
        while (!pending.isEmpty()) {
            auto *child = pending.takeLast();
            if (child->objectName() == name) return child;
            pending.append(child->childItems());
        }
        return nullptr;
    };
    auto *video = item("video");
    auto *rail = item("rail");
    if (!video || !rail) return 2;
    auto *functions = gl.functions();
    qInfo("Qt %s, GL %s, renderer %s", qVersion(), functions->glGetString(GL_VERSION), functions->glGetString(GL_RENDERER));
#ifdef Q_OS_MACOS
    if (shownInDock()) { qCritical("FAIL a headless run stays out of the Dock"); return 1; }
    qInfo("PASS a headless run stays out of the Dock");
#endif
    std::unique_ptr<QOpenGLFramebufferObject> target;
    // Pixels per point, as on a display that is scaled.
    qreal density = 1;
    const auto frame = [&] {
        gl.makeCurrent(&surface);
        if (const auto pixels = (QSizeF(window.size()) * density).toSize(); !target || target->size() != pixels) {
            target = std::make_unique<QOpenGLFramebufferObject>(pixels);
            auto picture = QQuickRenderTarget::fromOpenGLTexture(target->texture(), pixels);
            picture.setDevicePixelRatio(density);
            window.setRenderTarget(picture);
        }
        control.polishItems(); control.beginFrame(); control.sync(); control.render(); control.endFrame();
    };
    const auto capture = [&] { frame(); return target->toImage(); };
    // A software-rendered frame can take longer than the middle of a 200 ms
    // slide. Limit animation steps only while sampling intermediate geometry.
    // Idle deadlines and settled states still run on the normal clock.
    struct SlideClock : QAnimationDriver {
        qint64 time = 0;
        QElapsedTimer wall;
        SlideClock() { install(); }
        ~SlideClock() override { uninstall(); }
        void start() override {
            time = 0;
            wall.start();
            QAnimationDriver::start();
        }
        qint64 elapsed() const override { return time; }
        void tick() {
            if (!isRunning()) return;
            time += qMin<qint64>(wall.restart(), 32);
            advance();
        }
    };
    auto until = [&](const char *name, auto passed, SlideClock *clock = nullptr, int limitMs = 12000) {
        QElapsedTimer timeout; timeout.start();
        do {
            processSmokeEvents();
            if (clock) clock->tick();
            frame();
            if (!player.error.isEmpty()) break;
            if (passed()) { qInfo("PASS %s", name); return true; }
            // Keep draining subprocess pipes between frames. A blocking
            // 15 ms sleep can last 250 ms in a background macOS bundle.
            QEventLoop wait;
            QTimer::singleShot(15, Qt::PreciseTimer, &wait, &QEventLoop::quit);
            wait.exec(QEventLoop::ExcludeUserInputEvents);
        } while (timeout.elapsed() < limitMs);
        if (!output.isEmpty()) capture().save(output + ".failed.png");
        qCritical().noquote() << "FAIL" << name << player.error << "time" << player.position << "/" << player.duration;
        return false;
    };
    // mpv takes a pause a moment after Player sends it, and only then reports the time it stopped at.
    const auto stopped = [&](const char *name) {
        double last = -1;
        QElapsedTimer still;
        return until(name, [&] {
            int paused = 0;
            double time = -1;
            mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &paused);
            mpv_get_property(player.handle(), "time-pos", MPV_FORMAT_DOUBLE, &time);
            if (!still.isValid() || !paused || time != last || std::abs(player.position - time) > .001) still.start();
            last = time;
            return player.paused && still.elapsed() > 100;
        });
    };
    // Folder scans run on Qt's shared thread pool, and their results arrive as events. Once the pool has stayed idle
    // for a moment, no scan is left that could still open a file or ask for the next one.
    const auto scansDone = [&](const char *name) {
        QElapsedTimer idle;
        return until(name, [&] {
            if (!idle.isValid() || QThreadPool::globalInstance()->activeThreadCount()) idle.start();
            return idle.elapsed() > 300;
        });
    };
    const auto waitForSlide = [&](const char *name, auto check) {
        SlideClock clock;
        return until(name, check, &clock);
    };
    // Starts an animation and misses a slow frame, which leaves the animation clock behind until
    // the animation is deleted. Where Qt's own window clock is already installed, it stays in use
    // and misses the frame too.
    const auto delayAnimations = [&](SlideClock &clock) {
        QQmlComponent component(qmlEngine(&root));
        component.setData("import QtQuick\nItem { NumberAnimation on x { to: 1; duration: 60000 } }", {});
        std::unique_ptr<QObject> moving(component.create());
        if (!moving || !until("an animation runs", [&] { return moving->property("x").toDouble() > 0; }, &clock)) moving.reset();
        else QThread::msleep(1200);
        return moving;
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
        for (int y = video->height()/2; y < video->height(); ++y)
            for (int x = video->width()/5; x < video->width()*4/5; ++x) {
                auto c = im.pixelColor(x,y);
                if (c.red()>200 && c.green()>200 && c.blue()>200) ++count;
            }
        return count;
    };
    // Pages are created when they first open, so one that was never opened isn't there at all.
    const auto pageShown = [&](const char *name) {
        auto *page = root.findChild<QObject *>(name);
        return page && page->property("visible").toBool();
    };
    const auto callRoot = [&](const char *function) { return QMetaObject::invokeMethod(&root, function); };
    // Opens and closes a page, for checks that look inside it before they use it.
    const auto visitPage = [&](const char *function, const char *name) {
        return callRoot(function) && until("a page opens before its checks", [&] { return pageShown(name); }) &&
            QMetaObject::invokeMethod(root.findChild<QObject *>(name), "close") &&
            until("the page closes before its checks", [&] { return !pageShown(name); });
    };
    auto test = [&] {
        {
            int waiting = 0;
            for (auto *slot : root.findChildren<QQuickItem *>()) {
                if (!QByteArray(slot->metaObject()->className()).startsWith("OnDemand")) continue;
                ++waiting;
                if (auto *page = slot->property("item").value<QObject *>()) {
                    qCritical() << "FAIL a page is created before it opens" << page;
                    return false;
                }
            }
            for (const char *name : {"playbackMenu", "settingsWindow", "whatsNew", "shortcutsPopup", "createPanel", "onlinePanel",
                                     "equalizerWindow", "visualSync", "clipDrawer", "leftPanel", "folderUnavailable",
                                     "locateMismatch", "clearHistoryDialog"}) {
                if (!root.findChild<QObject *>(name)) continue;
                qCritical() << "FAIL a page is created before it opens" << name;
                return false;
            }
            if (waiting < 14) { qCritical() << "FAIL only" << waiting << "pages wait to be opened"; return false; }
            qInfo("PASS pages aren't created until they open");
        }
        History &history = player.history;
        const auto originalFile = QFileInfo(QCoreApplication::arguments().last()).canonicalFilePath();
        if (!until("playback and correctly oriented video pixels", [&] { return player.position > .1 && orientedVideo(); })) return false;
        QFocusEvent focusIn(QEvent::FocusIn);
        QCoreApplication::sendEvent(&window, &focusIn);
        const auto keyPress = [&](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QKeyEvent press(QEvent::KeyPress, key, modifiers, key == Qt::Key_Space ? " " : "");
            QCoreApplication::sendEvent(&window, &press);
            QKeyEvent release(QEvent::KeyRelease, key, modifiers);
            QCoreApplication::sendEvent(&window, &release);
            return press.isAccepted();
        };
        const auto mouse = [&](QPointF point, QEvent::Type type, Qt::MouseButtons buttons,
                               Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
            QMouseEvent event(type, point, point, window.mapToGlobal(point), button, buttons, modifiers);
            QCoreApplication::sendEvent(&window, &event);
        };
        const auto pointer = [&](QQuickItem *item, qreal fraction, QEvent::Type type) {
            mouse(item->mapToScene({item->width()*fraction, item->height()/2}), type,
                  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton);
        };
        // The test videos have their frame number, modulo 32, in the picture. A panel can leave black bars beside it.
        const auto frameNumber = [&] {
            const auto image = capture();
            const double height = qMin(video->height(), video->width() * 9 / 16), scale = height / 360;
            const QPointF corner((video->width() - 640 * scale) / 2, (video->height() - height) / 2);
            int number = 0;
            for (int bit = 0; bit < 5; ++bit)
                if (image.pixelColor(video->mapToScene(corner + QPointF(376 + 48 * bit, 90) * scale).toPoint()).green() > 128)
                    number |= 1 << bit;
            return number;
        };
        const auto click = [&](QQuickItem *item, qreal fraction) {
            if (!item) { player.fail("Missing control"); return; }
            pointer(item, fraction, QEvent::MouseButtonPress);
            pointer(item, fraction, QEvent::MouseButtonRelease);
        };
        const auto openSubmenu = [&](QQuickItem *row) {
            // Qt can close the submenu on the next hover update if the last
            // mouse move still points to a different row of the parent menu.
            pointer(row, .5, QEvent::MouseMove);
            click(row, .5);
        };
        const auto rightClickViewport = [&] {
            const QPointF point = video->mapToScene({video->width() * .85, video->height() * .8});
            for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, point, window.mapToGlobal(point), Qt::RightButton,
                                  type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            }
        };
        const auto openSubtitleMenu = [&] {
            if (!pageShown("playbackMenu")) rightClickViewport();
            auto *actions = root.findChild<QObject *>("playbackMenu");
            if (!actions) return false;
            if (!until("right-click offers a Subtitles submenu", [&] {
                auto *row = item("menuSubtitles");
                return actions->property("opened").toBool() && row && row->isVisible() && row->isEnabled();
            })) return false;
            auto *row = item("menuSubtitles");
            openSubmenu(row);
            return until("subtitle actions share a submenu inside the window", [&] {
                auto *submenu = row->property("subMenu").value<QObject *>();
                auto *bg = submenu ? submenu->property("background").value<QQuickItem *>() : nullptr;
                if (!bg || !submenu->property("opened").toBool() ||
                    !root.boundingRect().contains(bg->mapRectToScene(bg->boundingRect()))) return false;
                for (const char *name : {"menuOpenSubtitle", "menuFindSubtitles", "menuCreate", "menuVisualSync"}) {
                    auto *entry = item(name);
                    if (!entry || entry->property("menu").value<QObject *>() != submenu) return false;
                }
                return item("menuOpenSubtitle")->isVisible() && item("menuFindSubtitles")->isVisible() &&
                       item("menuVisualSync")->isVisible();
            });
        };
        if (qEnvironmentVariableIsSet("PLAYER_QT_QUIT_TEST")) {
#include "QuittingChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_START_TEST")) {
#include "StartScreenChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_LINES_TEST")) {
#include "LineSearchChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_LOOK_UP_TEST")) {
#include "LookUpChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_DRIVE_TEST")) {
#include "DriveChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_DRIVE_WORK_TEST")) {
#include "DriveWorkChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_FIRST_PICTURE_TEST")) {
#include "FirstPictureChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_CONTINUE_TEST")) {
#include "ContinueChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_PAUSED_END_TEST")) {
#include "PausedEndChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_SUBTITLE_SIZE_TEST")) {
#include "SubtitleSizeChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_TRANSLATION_TEST")) {
#include "TranslationChecks.inc"
            return true;
        }
        if (qEnvironmentVariableIsSet("PLAYER_QT_TRANSCRIPTION_TEST")) {
#include "TranscriptionChecks.inc"
            return true;
        }
        char *hwdec = mpv_get_property_string(player.handle(), "hwdec-current");
        const QByteArray startingDecoder(hwdec);
        qInfo("Active video decoder backend: %s", hwdec ? hwdec : "unreported");
        mpv_free(hwdec);
        auto *timeline = item("timeline");
        auto *picture = item("previewImage");
        auto *pip = item("pipButton");
        auto *feedback = item("feedback");
        auto *feedbackMessage = item("feedbackMessage");
        auto *feedbackChapter = item("feedbackChapter");
        auto *bar = item("feedbackProgress");
        auto *toggle = root.findChild<QObject *>("togglePlayback");
        if (!timeline || !picture || !pip || !feedback || !feedbackMessage || !feedbackChapter || !bar || !toggle) return false;
        // The offscreen window has no platform shortcut dispatcher, so L goes straight to its Shortcut.
        const auto loopKey = [&] {
            auto *shortcut = root.findChild<QObject *>("cycleLoop");
            return shortcut && shortcut->property("enabled").toBool() && shortcut->property("sequence") == "L" &&
                !shortcut->property("autoRepeat").toBool() && QMetaObject::invokeMethod(shortcut, "activated");
        };
        // No player keeps an end of a loop that is gone.
        const auto loopEnginesOff = [&] {
            for (auto *mpv : player.handles())
                for (const char *name : {"ab-loop-a", "ab-loop-b"}) {
                    char *value = mpv_get_property_string(mpv, name);
                    const bool off = value && QByteArray(value) == "no";
                    mpv_free(value);
                    if (!off) return false;
                }
            return true;
        };
        if (!until("History releases keyboard focus on playback", [&] {
            return window.activeFocusItem() == video;
        })) return false;
        const auto card = [&](const QString &symbol, const QString &message, bool progress = false) {
            return feedback->isVisible() && feedback->property("symbol") == symbol &&
                feedbackMessage->property("text") == message && !feedbackMessage->property("truncated").toBool() &&
                feedback->x() + feedback->width() <= root.width() - feedback->property("margin").toReal() &&
                bar->isVisible() == progress;
        };
        // Mirror PlayerApp.runInteractionSmokeTest. A property notification on its own
        // must never produce a card, even if it changes the transport button.
        if (!until("noAutomaticPlaybackIndicator", [&] { return !feedback->isVisible(); })) return false;
        const auto resizeVideo = [&] {
            // Inspect the very first frame at each size. Waiting for another frame
            // can hide a single flash, and paused video may never get another one.
            for (int width : {801, 802, 803, 804, 863, 901, 725, 658, 539, 537, 538, 800}) {
                window.resize(width, 546);
                processSmokeEvents();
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
        // Software GL can spend most of the 12-second fixture rendering the
        // first frame at each width. Give the live hover its own playback time.
        player.seek(1.);
        if (player.paused) player.togglePause();
        if (!until("playback advances from the start before live hover", [&] {
            return !player.paused && player.position > 1.1 && player.position < 6. && !feedback->isVisible();
        })) return false;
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
                && feedback->width() < 220 && feedback->property("duration") == 1500 && item("play")->property("symbol") == "play";
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".paused.png");
        const auto space = [&] { return keyPress(Qt::Key_Space); };
        const double pausedAt = player.position;
        if (!space() || !until("playIndicator from Space", [&] {
            return !player.paused && player.position > pausedAt + .05 && card("play", "Playing");
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".playing.png");
        auto *qualityPrefs = qobject_cast<Preferences *>(qmlContext(&root)->contextProperty("prefs").value<QObject *>());
        if (!qualityPrefs) return false;
        const bool softwareVideo = qualityPrefs->property("softwareVideo").toBool();
        int rgba = 0;
        if (mpv_get_property(player.handle(), "force-rgba-osd-rendering", MPV_FORMAT_FLAG, &rgba) < 0 ||
            bool(rgba) != softwareVideo) {
            qCritical() << "FAIL clipped subtitle rendering" << rgba << "software video" << softwareVideo;
            return false;
        }
        qInfo("PASS clipped subtitle rendering only on software video");
        if (PictureTaker::running != (softwareVideo ? 1 : 0)) {
            qCritical() << "FAIL threads that take mpv's pictures" << PictureTaker::running << "software video" << softwareVideo;
            return false;
        }
        qInfo("PASS a thread takes mpv's pictures only on software video");
        const auto highScale = softwareVideo ? "bilinear" : "lanczos";
        const auto scale = [&] {
            char *value = mpv_get_property_string(player.handle(), "scale");
            const QByteArray name(value);
            mpv_free(value);
            return name;
        };
        // Drive the same callback as the power monitor without changing host power.
        qualityPrefs->powerSourceChanged(false);
        qualityPrefs->powerSourceChanged(true);
        if (!until(softwareVideo ? "software video stays Efficient on battery" : "automatic unplug shows Efficient with a leaf during playback", [&] {
            return !player.paused && scale() == "bilinear" && (softwareVideo ? !card("leaf", "Efficient") : card("leaf", "Efficient"));
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".efficient.png");
        if (!space() || !space()) return false;
        // Start before each action, which can take a while to return after its card shows.
        QElapsedTimer elapsed;
        elapsed.start();
        if (!space() || !until("rapid toggles end paused", [&] {
            int paused = 0;
            return player.paused && card("pause", "Paused")
                && mpv_get_property(player.handle(), "pause", MPV_FORMAT_FLAG, &paused) >= 0 && paused;
        })) return false;
        if (!until("pause card remains visible before replacement", [&] {
            return elapsed.elapsed() >= 900 && card("pause", "Paused");
        })) return false;
        elapsed.restart();
        player.setVolume(45);
        if (!until("latestIndicatorOutlivesPreviousTimer", [&] {
            return elapsed.elapsed() >= 800 && card("volume", "Volume 45%", true);
        })) return false;
        if (!until("indicatorDismissedWhilePaused", [&] { return player.paused && !feedback->isVisible(); })) return false;
        if (elapsed.elapsed() < 1400 || elapsed.elapsed() > 2500) {
            qCritical() << "Unexpected card lifetime (ms)" << elapsed.elapsed();
            return false;
        }
        qualityPrefs->powerSourceChanged(false);
        if (!until(softwareVideo ? "software video stays Efficient on AC without a quality card" : "automatic plug-in shows High Quality with a plug while paused", [&] {
            return player.paused && scale() == highScale && (softwareVideo ? !feedback->isVisible() : card("powerplug", "High Quality"))
                && qualityPrefs->property("quality").toInt() == 0;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".high-quality.png");
        if (!until("quality card dismisses while paused", [&] { return player.paused && !feedback->isVisible(); })) return false;
        qualityPrefs->powerSourceChanged(false);
        if (feedback->isVisible()) { qCritical("FAIL repeated AC notification showed a card"); return false; }
        qualityPrefs->setProperty("quality", 1);
        qualityPrefs->powerSourceChanged(false);
        if (feedback->isVisible() || scale() != "bilinear") return false;
        qualityPrefs->setProperty("quality", 2);
        qualityPrefs->powerSourceChanged(true);
        if (feedback->isVisible() || scale() != highScale) return false;
        qualityPrefs->setProperty("quality", 0);
        if (feedback->isVisible()) return false;
        qInfo("PASS unchanged power, manual overrides and choosing Automatic stay silent");
        const auto speedIs = [&](double expected) {
            double actual = 0;
            return player.speed() == expected &&
                mpv_get_property(player.handle(), "speed", MPV_FORMAT_DOUBLE, &actual) >= 0 &&
                std::abs(actual - expected) < .00001;
        };
        const auto fineSpeed = Qt::AltModifier | Qt::ShiftModifier;
        const int initialVolume = player.volume();
        if (!speedIs(1) || !keyPress(Qt::Key_Up, Qt::AltModifier) ||
            !until("Alt+Up changes 1× to 2× while paused", [&] {
                return player.paused && speedIs(2) && card("speed", "Speed 2.000×");
            })) return false;
        if (!keyPress(Qt::Key_Down, fineSpeed) || !until("Alt+Shift+Down subtracts 0.1× at double speed", [&] {
            return speedIs(1.9) && card("speed", "Speed 1.900×");
        })) return false;
        if (!keyPress(Qt::Key_Down, Qt::AltModifier) || !speedIs(.9) ||
            !keyPress(Qt::Key_Up, fineSpeed) || !until("regular and fine steps return to 1×", [&] {
            return speedIs(1) && card("speed", "Speed 1.000×");
        })) return false;
        if (!keyPress(Qt::Key_Down, Qt::AltModifier) || !speedIs(.25)) return false;
        if (!keyPress(Qt::Key_Down, fineSpeed) || !speedIs(.25)) return false;
        player.setSpeed(4);
        if (!keyPress(Qt::Key_Up, Qt::AltModifier) || !speedIs(4)) return false;
        qInfo("PASS playback speed stays within 0.250× and 4.000×");
        if (!keyPress(Qt::Key_Backspace, Qt::AltModifier) || !until("Alt+Backspace resets speed and volume stays unchanged", [&] {
            return speedIs(1) && card("speed", "Speed 1.000×") && player.paused && player.volume() == initialVolume;
        })) return false;
        player.seek(4);
        if (!until("exact seek with feedback", [&] {
            return std::abs(player.position - 4.) < .2 && card("skipForward", "0:04 / 0:12", true);
        })) return false;
        if (!until("visible subtitle glyphs after the seek settles", [&] {
            int seeking = 1;
            return mpv_get_property(player.handle(), "seeking", MPV_FORMAT_FLAG, &seeking) >= 0 &&
                !seeking && whitePixels() > 70;
        })) return false;
        auto *cycleAspect = root.findChild<QObject *>("cycleAspect");
        if (!cycleAspect || cycleAspect->property("sequence") != "R" || qualityPrefs->property("rememberAspect").toBool()) return false;
        // Measure the fixture's blue band below the feedback card and above the subtitles.
        const auto pictureFits = [&](double ratio) {
            const auto image = capture();
            auto *area = item("videoViewport");
            const int y = qRound(area->height() * .6);
            int width = 0;
            for (int x = int(area->x()); x < area->x() + area->width(); ++x) {
                const auto pixel = image.pixelColor(x, y);
                if (pixel.blue() > pixel.red() + 80) ++width;
            }
            return std::abs(player.videoAspect - ratio) < .005 &&
                std::abs(width - qMin(area->width(), area->height() * ratio)) < 4;
        };
        const double aspectTime = player.position;
        int subtitlePixels = 0;
        for (double ratio : {16./9, 4./3, 1.6, 1.85, 2.35, 1., 16./9}) {
            if (!cycleAspect->property("enabled").toBool() || !QMetaObject::invokeMethod(cycleAspect, "activated") ||
                !until("R changes the paused picture and keeps the current subtitle and frame", [&] {
                    return player.paused && std::abs(player.position - aspectTime) < .02 && pictureFits(ratio) &&
                        card("video", "Aspect ratio: " + player.aspectRatios[player.aspectIndex]) && whitePixels() > 70;
                })) return false;
            if (!output.isEmpty()) capture().save(output + ".ratio-" + QString::number(player.aspectIndex) + ".png");
            // At 4:3 and 16:10 the picture fills the same height.
            if (player.aspectIndex == 2) subtitlePixels = whitePixels();
            if (player.aspectIndex == 3 && std::abs(whitePixels() - subtitlePixels) > subtitlePixels / 10) {
                qCritical() << "FAIL subtitle glyphs changed with picture width" << subtitlePixels << whitePixels();
                return false;
            }
        }
        if (player.aspectIndex != 0 || !PlaybackStore().load(originalFile).aspectRatio.isEmpty()) return false;
        if (softwareVideo) {
            // Keep the two-line cue paused while both dimensions change.
            // Check the first frame so a later redraw can't mask missing text.
            const auto original = window.size();
            for (const auto size : {QSize(901, 601), QSize(539, 383), original}) {
                window.resize(size);
                processSmokeEvents();
                if (whitePixels() <= 70) {
                    qCritical() << "FAIL subtitle glyphs on first resize frame" << size;
                    return false;
                }
            }
            qInfo("PASS subtitle glyphs survive software video resizes");
        }
        if (!output.isEmpty() && !capture().save(output)) { qCritical("Could not save capture"); return false; }
        {
            auto *sync = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
            auto *audioWave = qobject_cast<AudioWaveform *>(qmlContext(&root)->contextProperty("audioWave").value<QObject *>());
            if (!sync || !audioWave) return false;
            auto *side = item("syncPane");
            auto *viewport = item("videoViewport");
            const bool transcript = root.property("transcriptEnabled").toBool();
            if (!viewport || (transcript && !side)) return false;
            // The offscreen window has no platform shortcut dispatcher.
            const auto toggleSync = [&](bool visual) {
                auto *shortcut = root.findChild<QObject *>(visual ? "toggleVisualSync" : "toggleSubtitleTiming");
                return shortcut && shortcut->property("enabled").toBool()
                    && shortcut->property("sequence").toString() == (visual ? "Ctrl+S" : "Ctrl+Alt+S")
                    && QMetaObject::invokeMethod(shortcut, "activated");
            };
            const auto originalSize = video->size();
            pointer(video, .12, QEvent::MouseMove);
            if (!toggleSync(true)) return false;
            auto *bottom = item("visualSync");
            if (!bottom || !waitForSlide("drawer animates over stable video backing", [&] {
                return bottom->opacity() > 0 && bottom->opacity() < 1 && viewport->height() < originalSize.height()
                    && video->size() == originalSize;
            })) return false;
            if (!until("visual sync opens below the full-width controller without the transcript", [&] {
                return bottom->opacity() == 1 && (!side || !side->isVisible()) && !sync->rows().isEmpty()
                    && rail->width() == root.width() && rail->y() + rail->height() == bottom->y()
                    && video->height() == rail->y();
            })) return false;
            if (!until("visual sync decodes the selected audio waveform", [&] {
                // Sounds are drawn as they arrive. The status clears once the view is complete.
                return audioWave->peaks(0, 12, 120).size() == 120 && audioWave->status().isEmpty();
            })) return false;
            // Scroll past our 12-second fixture. An empty decode must not discard
            // the audio we can still use when the user scrolls back.
            const auto originalPeaks = audioWave->peaks(0, 12, 120);
            audioWave->waveform(400, 10);
            if (!until("an empty audio range keeps the previous waveform", [&] {
                return audioWave->status().startsWith("No audio waveform") &&
                       audioWave->peaks(0, 12, 120) == originalPeaks;
            })) return false;
            audioWave->waveform(800, 10);
            audioWave->waveform(0, 12);
            QElapsedTimer returned;
            returned.start();
            if (!until("returning to buffered audio cancels a pending decode", [&] {
                return returned.elapsed() > 250 && audioWave->status().isEmpty() &&
                       audioWave->peaks(0, 12, 120) == originalPeaks;
            })) return false;
            sync->select(0);
            auto *plot = item("syncTimeline");
            if (!plot) return false;
            const auto wheel = [&](int delta, Qt::KeyboardModifiers modifiers = Qt::ControlModifier) {
                const auto point = plot->mapToScene(plot->boundingRect().center());
                QWheelEvent event(point, window.mapToGlobal(point), {}, QPoint(0, delta), Qt::NoButton,
                                  modifiers, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(&window, &event);
            };
            wheel(120);
            if (!until("modified scroll zooms the visual timeline", [&] {
                return bottom->property("span").toDouble() < 30;
            })) return false;
            wheel(-120);
            if (!until("reverse zoom restores the thirty-second range", [&] {
                return std::abs(bottom->property("span").toDouble() - 30.) < .001;
            })) return false;
            // The fixture lasts 12 seconds. Zoom in five notches and pan to its start.
            wheel(600);
            wheel(1200, Qt::NoModifier);
            const auto origin = [&] { return bottom->property("origin").toDouble(); };
            const auto span = [&] { return bottom->property("span").toDouble(); };
            const double zoomed = span();
            const auto cueRects = [&] {
                QMap<int, QRectF> rects;
                for (auto *child : plot->childItems())
                    if (child->objectName() == "waveformCue")
                        rects.insert(child->property("index").toInt(), child->mapRectToScene(child->boundingRect()));
                return rects.values();
            };
            if (!until("zoomed timeline shows all three test cues", [&] {
                return origin() == 0 && zoomed < player.duration && cueRects().size() == 3;
            })) return false;
            const auto cueX = cueRects()[1].x();
            const auto pausedPosition = player.position;
            QPointingDevice pad("Test trackpad", 42, QInputDevice::DeviceType::TouchPad,
                                QPointingDevice::PointerType::Finger, QInputDevice::Capability::PixelScroll, 2, 0);
            const auto swipe = [&](QPoint pixels, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
                                   Qt::ScrollPhase phase = Qt::ScrollUpdate) {
                const auto point = plot->mapToScene({plot->width() / 4, plot->property("cueTop").toReal() + 8});
                // A gesture can start with just pixels. Subsequent updates also carry wheel units.
                QWheelEvent event(point, window.mapToGlobal(point), pixels,
                                  phase == Qt::ScrollBegin ? QPoint() : pixels * 2, Qt::NoButton, modifiers,
                                  phase, false, Qt::MouseEventSynthesizedBySystem, &pad);
                QCoreApplication::sendEvent(&window, &event);
            };
            swipe({40, 0}, Qt::NoModifier, Qt::ScrollBegin);
            if (!until("horizontal trackpad scroll pans visual sync by the finger distance", [&] {
                const auto rects = cueRects();
                return rects.size() == 3 && std::abs(cueX - rects[1].x() - 40) < .01 && span() == zoomed;
            })) return false;
            swipe({1, 30});
            if (!until("vertical trackpad scroll uses the dominant axis", [&] {
                return std::abs(origin() * plot->width() / span() - 70) < .01;
            })) return false;
            const double anchorTime = origin() + span() / 4;
            swipe({50, 0}, Qt::ControlModifier);
            if (!until("modified trackpad scroll zooms around the pointer without seeking", [&] {
                return span() < zoomed && std::abs(origin() + span() / 4 - anchorTime) < .001
                    && std::abs(player.position - pausedPosition) < .01 && !sync->canUndo();
            })) return false;
            swipe({0, -50}, Qt::ControlModifier);
            swipe({-160, 0});
            swipe({}, Qt::NoModifier, Qt::ScrollEnd);
            if (!until("reverse scroll stops at the start of the timeline", [&] {
                return origin() == 0 && std::abs(span() - zoomed) < .001;
            })) return false;
            wheel(-120, Qt::NoModifier);
            if (!until("mouse wheel pans without zooming or seeking", [&] {
                return origin() > 0 && std::abs(span() - zoomed) < .001 && std::abs(player.position - pausedPosition) < .01;
            })) return false;
            wheel(120, Qt::NoModifier);
            wheel(-600);
            // Compare the drag preview with the first frames after mouse-up.
            if (!until("three subtitle cues ready for dragging", [&] {
                return std::abs(span() - 30.) < .001 && cueRects().size() == 3;
            })) return false;
            if (!until("sync preserves Windows-1252 accents and punctuation", [&] {
                const auto rows = sync->range(4., .1);
                return rows.size() == 1 && rows.first().toMap()["text"].toString().contains(QStringLiteral("“café”"));
            })) return false;
            const auto original = cueRects();
            const QPointF middle = original[1].center();
            const auto preview = [&](int dx, bool scoped) {
                const auto rects = cueRects();
                if (rects.size() != 3 || sync->canUndo() || !bottom->property("gesture").toBool()) return false;
                for (int i = 0; i < 3; ++i) {
                    const int expected = scoped && i == 0 ? 0 : dx;
                    if (std::abs(rects[i].x() - original[i].x() - expected) > .1) return false;
                }
                return true;
            };
            const QPointF right = middle + QPointF(52, 0);
            mouse(middle, QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(right, QEvent::MouseMove, Qt::LeftButton, Qt::AltModifier);
            swipe({0, 40}, Qt::ControlModifier);
            if (!until("all cues move together during drag before committing", [&] { return preview(52, false); })) return false;
            if (!output.isEmpty()) capture().save(output + ".dragging.png");
            if (!until("focus outline covers the zero-second gridline", [&] {
                const auto im = capture();
                const auto corner = plot->mapToScene({}).toPoint();
                return plot->hasActiveFocus()
                    && im.pixelColor(corner + QPoint(0, 45)).rgb() == root.property("accent").value<QColor>().rgb();
            })) return false;
            QMetaObject::invokeMethod(bottom, "cancelDrag");
            mouse(right, QEvent::MouseButtonRelease, Qt::NoButton);
            if (!until("cancel restores every cue without an undo entry", [&] {
                return cueRects() == original && !sync->canUndo();
            })) return false;
            const auto drop = [&](QPointF point, const QString &name) {
                const auto expected = cueRects();
                const auto selected = expected[1].toAlignedRect().adjusted(2, 2, -2, -2);
                const auto previewImage = capture().copy(selected);
                mouse(point, QEvent::MouseButtonRelease, Qt::NoButton);
                // Render before dispatching queued callbacks. An eventual match
                // would miss a one-frame jump back to the pre-drag positions.
                for (int i = 0; i < 4; ++i) {
                    if (i) processSmokeEvents();
                    const auto image = capture();
                    const auto actual = cueRects();
                    bool stable = actual.size() == expected.size();
                    for (int j = 0; stable && j < actual.size(); ++j)
                        stable = actual[j].toRect() == expected[j].toRect();
                    const bool sameText = image.copy(selected) == previewImage;
                    if (!sync->canUndo() || bottom->property("gesture").toBool() || !stable || !sameText) {
                        qCritical() << "FAIL subtitle drop" << name << "frame" << i << expected << actual
                                    << "undo" << sync->canUndo() << "gesture" << bottom->property("gesture")
                                    << "geometry" << stable << "pixels" << sameText;
                        if (!output.isEmpty()) image.save(output + ".drop-failed.png");
                        return false;
                    }
                }
                qInfo().noquote() << "PASS" << name << "drop preserves preview from the first frame";
                return true;
            };
            mouse(middle, QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(right, QEvent::MouseMove, Qt::LeftButton, Qt::AltModifier);
            if (!preview(52, false) || !drop(right, "whole-track")) return false;
            sync->undo();
            if (!until("undo restores the original positions after a drop", [&] {
                return cueRects() == original && !sync->canUndo();
            })) return false;
            const QPointF left = middle - QPointF(26, 0);
            mouse(middle, QEvent::MouseButtonPress, Qt::LeftButton, Qt::ControlModifier);
            mouse(left, QEvent::MouseMove, Qt::LeftButton, Qt::AltModifier);
            if (!until("scoped drag moves later cues and separates overlaps live", [&] {
                return preview(-26, true) && cueRects()[1].top() > original[0].bottom();
            })) return false;
            if (!drop(left, "scoped")) return false;
            if (!until("release applies the previewed scope once", [&] {
                const double delta = -26 * 30. / plot->width();
                return sync->canUndo() && player.timing().shift(.1) == 0
                    && std::abs(player.timing().shift(3) - delta) < .001
                    && std::abs(player.timing().shift(7) - delta) < .001;
            })) return false;
            sync->undo();
            sync->select(0);
            plot->forceActiveFocus();
            // Shift with an arrow seeks five seconds there and back, inside the 12-second fixture.
            const auto before = player.position;
            const bool back = before >= 5;
            struct Seek { Qt::Key key; double target; };
            for (const Seek &seek : {Seek{back ? Qt::Key_Left : Qt::Key_Right, before + (back ? -5 : 5)},
                                     Seek{back ? Qt::Key_Right : Qt::Key_Left, before}}) {
                if (!keyPress(seek.key, Qt::ShiftModifier) || !until("focused waveform seeks with the arrows and leaves timing alone", [&] {
                    return std::abs(player.position - seek.target) < .05 && std::abs(player.timing().offset) < .001 &&
                        !player.timing().shift(7) && window.activeFocusItem() == plot;
                })) return false;
            }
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
            window.resize(320, 200);
            if (!until("small visual drawer keeps controller and plot in bounds", [&] {
                return rail->y() > 0 && plot->height() >= 50 && bottom->y() + bottom->height() == 200;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".small-sync.png");
            auto *search = item("syncSearch");
            auto *undo = item("syncUndo");
            auto *save = item("syncExport");
            if (!search || !undo || !save || !save->isEnabled() || item("syncMore")) return false;
            click(item("syncOpenSearch"), .5);
            if (!until("compact drawer shows inline search and export together", [&] {
                return search->hasActiveFocus() && search->isVisible() && save->isVisible()
                    && search->mapToScene({search->width(), 0}).x() < undo->mapToScene({}).x();
            })) return false;
            search->setProperty("text", "cafe subtitel");
            if (!until("accent-insensitive fuzzy match selects the line without seeking", [&] {
                return sync->selected() == 1 && !root.property("canControl").toBool()
                    && std::abs(player.position - before) < .1;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".small-sync-search.png");
            search->setProperty("text", "line");
            if (!until("search leaves surrounding subtitle blocks visible", [&] {
                return sync->selected() == 0 && item("syncNextMatch")->isVisible() && cueRects().size() == 3;
            })) return false;
            click(item("syncNextMatch"), .5);
            if (!until("next result selects the second subtitle", [&] { return sync->selected() == 1; })) return false;
            keyPress(Qt::Key_Escape);
            if (!until("Escape clears search without closing the waveform", [&] {
                return !search->isVisible() && bottom->isEnabled() && sync->adjusted();
            })) return false;
            window.resize(800, 546);
            if (!until("visual drawer recovers after resizing", [&] { return bottom->width() == 800; })) return false;
            player.setDelay(false, .4);
            sync->shift(.6, true);
            click(undo, .5);
            if (!until("undo removes only the last scoped edit", [&] {
                return sync->canUndo() && std::abs(player.timing().offset-.4)<.001 &&
                    std::abs(player.timing().shift(3)-.3)<.001;
            })) return false;
            click(undo, .5);
            if (!until("undo restores prior whole-track timing", [&] {
                return sync->canUndo() && std::abs(player.timing().offset)<.001 && player.timing().shift(.1)>.29;
            })) return false;
            click(undo, .5);
            if (!until("undo restores original cues and exhausts history", [&] {
                return !sync->canUndo() && !undo->isEnabled() && player.timing().shifts.empty();
            })) return false;
            const auto selectCue = [&](int index) {
                const auto point = cueRects().at(index).center();
                mouse(point, QEvent::MouseButtonPress, Qt::LeftButton);
                mouse(point, QEvent::MouseButtonRelease, Qt::NoButton);
            };
            search->setProperty("text","cafe");
            if (!output.isEmpty()) capture().save(output + ".sync-search.png");
            search->setProperty("text","");
            selectCue(1);
            const double firstPoint = player.position;
            sync->match(false);
            if (!until("matched cue starts at the paused cursor", [&] {
                return sync->firstLine() == 1 &&
                    std::abs(player.timing().videoTime(3, 3) - firstPoint) < .001;
            })) return false;
            player.seek(9);
            if (!until("first match survives seeking", [&] {
                return sync->anchored() && std::abs(player.position - 9.) < .1;
            })) return false;
            const double secondPoint = player.position;
            selectCue(2);
            sync->match(true);
            if (!until("two-point correction aligns both cues and changes the rate", [&] {
                return !sync->anchored() && sync->rate() > 1.1 &&
                    std::abs(player.timing().videoTime(3, 3) - firstPoint) < .001 &&
                    std::abs(player.timing().videoTime(7, 7) - secondPoint) < .001;
            })) return false;
            const double subtitleRate = sync->rate();
            player.setSpeed(.98);
            if (!until("playback speed leaves subtitle drift correction alone", [&] {
                return speedIs(.98) && sync->rate() == subtitleRate && player.timing().rate == subtitleRate;
            })) return false;
            player.setSpeed(1);
            QTemporaryDir exports;
            QFile captions(exports.filePath("corrected.srt"));
            bool saved = false;
            sync->exportTo(captions.fileName(), false, [&saved](bool done) { saved = done; });
            if (!exports.isValid() || !saved || !captions.open(QIODevice::ReadOnly)) return false;
            const auto exported = SubtitleTiming::parseSrt(captions.readAll());
            if (!until("standalone SRT preserves both matches and text", [&] {
                return exported.size() == 3 && std::abs(exported[1].start - firstPoint) < .001
                    && std::abs(exported[2].start - secondPoint) < .001 && exported[1].text.contains(QStringLiteral("café"));
            })) return false;
            sync->reset();
            if (!until("reset restores the track after drift correction", [&] {
                return !sync->adjusted() && sync->canUndo() && !sync->anchored() && cueRects() == original;
            })) return false;
            // Visual sync fixes drift around a pinned line and keeps scoped shifts.
            sync->select(1);
            sync->shift(.5, true);
            auto *drift = item("syncDrift");
            click(drift, .5);
            if (!until("fix drift replaces the offset chips with pin controls", [&] {
                return bottom->property("drifting").toBool() && item("syncPin")->isVisible()
                    && !item("subtitleSyncOffset")->isVisible() && std::abs(player.timing().shift(3) - .5) < .001;
            })) return false;
            // Twelve seconds of audio can't establish a drift. Say so and leave the timing alone.
            click(item("syncDetectDrift"), .5);
            if (!until("drift detection reports too little audio without changing timing", [&] {
                const auto t = player.timing();
                return !sync->detecting() && sync->status().contains("enough") && item("syncDetectDrift")->isEnabled()
                    && t.rate == 1 && std::abs(t.offset) < .001 && std::abs(t.shift(3) - .5) < .001;
            })) return false;
            selectCue(0);
            click(item("syncPin"), .5);
            if (!until("pin keeps the selected line at its current time", [&] {
                return sync->pinned() == 0 && std::abs(sync->pinTime() - .1) < .001
                    && item("syncPinned")->isVisible() && item("syncMatchCursor")->isVisible()
                    && item("syncPinMarker")->isVisible();
            })) return false;
            const auto unstretched = cueRects();
            const double perPixel = span() / plot->width();
            mouse(unstretched[2].center(), QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(unstretched[2].center() + QPointF(10, 0), QEvent::MouseMove, Qt::LeftButton, Qt::AltModifier);
            if (!until("dragging away from the pin previews a proportional stretch", [&] {
                const auto rects = cueRects();
                return rects.size() == 3 && bottom->property("gesture").toBool()
                    && std::abs(rects[0].x() - unstretched[0].x()) < .6
                    && std::abs(rects[2].x() - unstretched[2].x() - 10) < .6
                    && rects[1].x() - unstretched[1].x() > 1 && rects[1].x() - unstretched[1].x() < 9;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".drift-stretch.png");
            mouse(unstretched[2].center() + QPointF(10, 0), QEvent::MouseButtonRelease, Qt::NoButton, Qt::AltModifier);
            const double stretchedEnd = 7.5 + 10 * perPixel;
            if (!until("releasing applies one rate and keeps the pin and scoped shift", [&] {
                const auto t = player.timing();
                return !bottom->property("gesture").toBool() && t.rate > 1.01
                    && std::abs(t.videoTime(.1, .1) - .1) < .001 && std::abs(t.videoTime(7, 7) - stretchedEnd) < .01
                    && std::abs(t.shift(3) - .5) < .001 && sync->pinned() == 0;
            })) return false;
            player.seek(8);
            if (!until("seeking keeps drift mode and the pin", [&] {
                return std::abs(player.position - 8.) < .1 && bottom->property("drifting").toBool() && sync->pinned() == 0;
            })) return false;
            sync->select(2);
            const double cursor = player.position;
            click(item("syncMatchCursor"), .5);
            if (!until("match to cursor starts the selected line at the paused cursor", [&] {
                const auto t = player.timing();
                return std::abs(t.videoTime(7, 7) - cursor) < .001 && std::abs(t.videoTime(.1, .1) - .1) < .001;
            })) return false;
            plot->forceActiveFocus();
            keyPress(Qt::Key_Right, Qt::ControlModifier);
            if (!until("arrow keys stretch the selected line while pinned", [&] {
                return std::abs(player.timing().videoTime(7, 7) - cursor - .1) < .001
                    && std::abs(player.timing().videoTime(.1, .1) - .1) < .001;
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".drift.png");
            click(undo, .5);
            if (!until("undo removes one drift step", [&] {
                return std::abs(player.timing().videoTime(7, 7) - cursor) < .001;
            })) return false;
            sync->select(0);
            if (sync->stretch(0, 2) || !sync->status().contains("pinned")) return false;
            if (sync->stretch(2, 11) || !sync->status().contains("10%")
                || std::abs(player.timing().videoTime(7, 7) - cursor) > .001) return false;
            auto *escape = root.findChild<QObject *>("escape");
            if (!escape || !escape->property("enabled").toBool() || !QMetaObject::invokeMethod(escape, "activated")) return false;
            if (!until("Escape leaves drift mode and keeps the correction", [&] {
                return !bottom->property("drifting").toBool() && sync->pinned() < 0 && bottom->isEnabled()
                    && item("subtitleSyncOffset")->isVisible() && drift->property("text").toString().startsWith("Drift")
                    && player.timing().rate > 1.01;
            })) return false;
            sync->reset();
            if (!until("reset clears drift and scoped shifts", [&] {
                return !sync->adjusted() && drift->property("text").toString() == "Fix drift…" && cueRects() == original;
            })) return false;
            // The drawer reads the lines again on every rowsChanged, also while a track is being replaced.
            bool staleRows = false;
            const auto watch = QObject::connect(sync, &SubtitleSync::rowsChanged, sync, [&] {
                staleRows |= !sync->hasCues() && !sync->rows().isEmpty();
            });
            player.cycleTrack(false);
            const bool emptied = until("turning subtitles off empties the open drawer", [&] {
                return !sync->hasTrack() && sync->rows().isEmpty() && cueRects().isEmpty();
            });
            player.cycleTrack(false);
            const bool restored = emptied && until("turning subtitles on fills the open drawer again", [&] {
                return sync->hasCues() && cueRects() == original;
            });
            QObject::disconnect(watch);
            if (!restored) return false;
            if (staleRows) {
                qCritical("FAIL a track change announces lines that are already gone");
                return false;
            }
            sync->select(0);
            player.seek(4);
            if (!until("subtitle reset restores playback text", [&] {
                return std::abs(player.position - 4.) < .1 && whitePixels() > 70;
            })) return false;
            if (!transcript) {
                if (!until("transcript disabled without a search field or active shortcut", [&] {
                    const auto rects = cueRects();
                    return !side && !item("subtitleSearch") && !toggleSync(false)
                        && !rects.isEmpty() && rects.first().height() == 21;
                })) return false;
                plot->forceActiveFocus();
                if (!toggleSync(true) || !until("closing visual sync restores playback geometry and focus", [&] {
                    return !bottom->isVisible() && video->size() == originalSize && window.activeFocusItem() == video;
                })) return false;
                if (!toggleSync(true) || !waitForSlide("visual sync begins reopening", [&] {
                    return bottom->opacity() > .1 && bottom->opacity() < .95;
                })) return false;
                if (!toggleSync(true) || !until("reversing the drawer restores full video", [&] {
                    return !bottom->isVisible() && viewport->size() == originalSize && video->size() == originalSize;
                })) return false;
            } else {
                if (!toggleSync(false) || !until("timing panel shares selection with full-width visual drawer", [&] {
                    return side->opacity() == 1 && side->height() == bottom->y() && side->x() == rail->width()
                        && video->width() == rail->width() && bottom->width() == root.width() && sync->selected() == 0;
                })) return false;
                if (!until("subtitle sidecar hides format, aligns time above dialogue and uses slim cues", [&] {
                    const auto *stamp = visualChild(side, "cueTimestamp");
                    const auto *text = visualChild(side, "cueDialogue");
                    const auto *cue = visualChild(plot, "waveformCue");
                    if (!stamp || !text || !cue || !sync->hasTrack() || item("subtitleTrackLabel")->isVisible()) return false;
                    const auto top = stamp->mapToScene({});
                    const auto below = text->mapToScene({});
                    return top.x() == below.x() && top.y() + stamp->height() < below.y() && cue->height() == 21;
                })) return false;
                pointer(video, .5, QEvent::MouseMove);
                if (!output.isEmpty()) capture().save(output + ".both.png");
                item("subtitleSearch")->forceActiveFocus();
                if (!toggleSync(true) || !until("timing panel stays beside controller when visual sync closes", [&] {
                    return side->height() == root.height() && !bottom->isVisible() && side->isVisible()
                        && video->height() == rail->y() && sync->selected() == 0;
                })) return false;
                if (!output.isEmpty()) capture().save(output + ".timing.png");
                if (!toggleSync(false) || !until("closing timing restores playback geometry and focus", [&] {
                    return !side->isVisible() && video->size() == originalSize && window.activeFocusItem() == video;
                })) return false;
                if (!toggleSync(false) || !waitForSlide("timing slides beside a stable video surface", [&] {
                    return side->opacity() > .1 && side->opacity() < .95 && video->size() == originalSize
                        && viewport->width() == side->x() && viewport->width() < originalSize.width();
                })) return false;
                if (!toggleSync(false) || !until("reversing mid-transition restores full video", [&] {
                    return !side->isVisible() && viewport->size() == originalSize && video->size() == originalSize;
                })) return false;
            }
        }
        {
            auto &clips = *qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
#include "ClipChecks.inc"
        }
        player.toggleSubtitles();
        if (!until("subtitle toggle removes glyphs", [&] { return !player.subtitles && whitePixels() < 20; })) return false;
        auto *tools = root.findChild<QObject *>("tools");
        if (!tools) return false;
        const auto closeTools = [&] {
            QMetaObject::invokeMethod(tools, "close");
            return until("tools finish closing", [&] { return !tools->property("visible").toBool(); });
        };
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
        if (!closeTools()) return false;
        if (!keyPress(Qt::Key_Up) || !until("Up raises volume after closing popover", [&] { return volumeIs(55); })) return false;
        if (!keyPress(Qt::Key_Down) || !until("Down lowers volume", [&] { return volumeIs(50); })) return false;
        // With a boost, a louder volume waits for the sound that mpv has buffered.
        const auto heard = [&] {
            double actual = -1;
            mpv_get_property(player.handle(), "volume", MPV_FORMAT_DOUBLE, &actual);
            return qRound(actual);
        };
        const auto bass = AudioEqualizer::preset("bass");
        player.setEqualizer(bass);
        player.togglePause();
        if (!until("Bass boost plays", [&] { return !player.paused && player.soundPlaying(bass); })) return false;
        QElapsedTimer waiting;
        waiting.start();
        player.setVolume(100);
        if (!until("a louder volume follows the buffered sound", [&] { return volumeIs(100); })) return false;
        // mpv buffers 200 ms.
        if (waiting.elapsed() < 200) { qCritical() << "The volume rose before the buffered sound had played" << waiting.elapsed(); return false; }
        player.setVolume(50);
        if (!until("a boost lets the volume down", [&] { return volumeIs(50); })) return false;
        player.togglePause();
        if (!until("pause with a boost", [&] { return player.paused; })) return false;
        player.setVolume(100);
        waiting.start();
        if (!until("buffered sound keeps the volume while paused", [&] { return waiting.elapsed() > 600; })) return false;
        if (heard() != 50) { qCritical("The volume rose while paused"); return false; }
        player.togglePause();
        if (!until("the volume rises after resuming", [&] { return !player.paused && volumeIs(100); })) return false;
        player.togglePause();
        player.setVolume(50);
        player.setEqualizer({});
        if (!until("paused again without a boost", [&] { return player.paused && volumeIs(50); })) return false;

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
        {
            QTemporaryDir shots;
            if (!shots.isValid()) return false;
            qualityPrefs->setScreenshotFolder(shots.path());
            const auto activateScreenshot = [&](bool withSubtitles) {
                auto *shortcut = root.findChild<QObject *>(withSubtitles ? "captureFrameWithSubtitles" : "captureFrame");
                return shortcut && shortcut->property("enabled").toBool() &&
                    shortcut->property("sequence") == (withSubtitles ? "Shift+C" : "C") &&
                    !shortcut->property("autoRepeat").toBool() && QMetaObject::invokeMethod(shortcut, "activated");
            };
            const auto files = [&] { return QDir(shots.path()).entryList({"*.png"}, QDir::Files); };
            // A PNG can appear before mpv replies. Wait for each save so its
            // confirmation cannot replace the next transport action's feedback.
            int saved = 0;
            QObject observer;
            QObject::connect(&player, &Playback::indicatorRequested, &observer, [&](const QString &symbol) {
                if (symbol == "camera") ++saved;
            });
            const auto saveFrame = [&](bool withSubtitles, const char *name, auto check) {
                const auto before = files();
                return activateScreenshot(withSubtitles) && until(name, [&] {
                    if (saved != before.size() + 1 || !card("camera", "Screenshot saved") ||
                        root.property("clipEditing").toBool()) return false;
                    auto added = files();
                    for (const auto &file : before)
                        if (!added.removeOne(file)) return false;
                    if (added.size() != 1) return false;
                    const QImage image(shots.filePath(added.first()));
                    return image.size() == QSize(640, 360) && image.pixelColor(30, 30).red() > 200 && check(image);
                });
            };
            player.cycleTrack(false);
            if (!until("subtitle overlay is visible before capture", [&] {
                return player.subtitles && whitePixels() > 70 && frameCode(video) == previousCode;
            })) return false;
            const auto matchesFrame = [&](const QImage &image) {
                int code = 0;
                for (int bit = 0; bit < 5; ++bit)
                    if (image.pixelColor(376 + 48 * bit, 90).green() > 128) code |= 1 << bit;
                return code == previousCode;
            };
            const auto position = player.position;
            QImage clean;
            if (!saveFrame(false, "paused screenshot saves the displayed frame without controls or subtitles", [&](const QImage &image) {
                if (!player.paused || !matchesFrame(image)) return false;
                for (int y = 200; y < 360; ++y)
                    for (int x = 0; x < 640; ++x)
                        if (image.pixelColor(x, y).blue() < 200 || image.pixelColor(x, y).red() > 60) return false;
                clean = image;
                return true;
            })) return false;
            if (!saveFrame(false, "a second screenshot preserves the first PNG", [&](const QImage &image) {
                return player.paused && frameCode(video) == previousCode && image == clean;
            })) return false;
            // Yellow glyphs on the blue half distinguish the chosen style from default white text.
            if (mpv_set_property_string(player.handle(), "sub-color", "#FFFF00") < 0) return false;
            if (!until("subtitle style applied before capture", [&] { return whitePixels() < 20; })) return false;
            const auto styled = [](const QImage &image) {
                int yellow = 0;
                for (int y = 200; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) {
                        const auto pixel = image.pixelColor(x, y);
                        const int level = qMin(pixel.red(), pixel.green());
                        if (level > 160 && level - pixel.blue() > 60) ++yellow;
                    }
                return yellow > 70;
            };
            if (!saveFrame(true, "Shift+C captures the paused frame and subtitle styling", [&](const QImage &image) {
                return player.paused && matchesFrame(image) && styled(image);
            })) return false;
            player.toggleSubtitles();
            if (!until("subtitles hidden before capture", [&] { return !player.subtitles; }) ||
                !saveFrame(true, "Shift+C matches C and leaves subtitles hidden", [&](const QImage &image) {
                    return !player.subtitles && image == clean;
                })) return false;
            player.toggleSubtitles();
            if (!until("subtitles restored before playback", [&] { return player.subtitles; })) return false;
            const double delay = player.subtitleDelay;
            // At 5.28 s this puts the same frame in the gap between 2.5 and 3 s.
            player.setDelay(false, 2.5);
            if (!until("selected track is between cues", [&] { return timing("sub-delay", 2.5); }) ||
                !saveFrame(true, "Shift+C matches C between cues", [&](const QImage &image) {
                    return player.subtitles && image == clean;
                })) return false;
            player.setDelay(false, delay);
            if (!space() || !until("playback resumes after screenshots", [&] {
                return !player.paused && player.position > position + .1;
            })) return false;
            const auto playingAt = player.position;
            if (!saveFrame(true, "Shift+C captures styled subtitles during playback", styled)) return false;
            if (mpv_set_property_string(player.handle(), "sub-color", "#FFFFFF") < 0) return false;
            if (!saveFrame(false, "saving a screenshot lets playback continue", [&](const QImage &) {
                return !player.paused && player.position > playingAt;
            })) return false;
            if (!space() || !until("pause after playing screenshot", [&] { return player.paused; })) return false;
            player.cycleTrack(false);
            qualityPrefs->setScreenshotFolder(shots.filePath("missing"));
            if (!activateScreenshot(false) || !player.error.contains("Settings") || files().size() != saved) return false;
            player.dismissError();
            qualityPrefs->setScreenshotFolder({});
        }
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
        const auto shiftKey = [&](bool held) {
            QKeyEvent key(held ? QEvent::KeyPress : QEvent::KeyRelease, Qt::Key_Shift,
                          held ? Qt::NoModifier : Qt::ShiftModifier);
            QCoreApplication::sendEvent(&window, &key);
        };
        const auto skipButtons = [&](int seconds) {
            for (const auto *name : {"back", "forward"}) {
                auto *button = item(name);
                if (!button || !button->isVisible() ||
                    button->property("symbol").toString() != QString::fromLatin1(name) + QString::number(seconds) ||
                    !button->property("label").toString().contains(QString::number(seconds))) return false;
            }
            return true;
        };
        const auto shiftClick = [&](const char *name) {
            auto *button = item(name);
            const auto point = button->mapToScene(button->boundingRect().center());
            mouse(point, QEvent::MouseButtonPress, Qt::LeftButton, Qt::ShiftModifier);
            mouse(point, QEvent::MouseButtonRelease, Qt::NoButton, Qt::ShiftModifier);
        };
        shiftKey(true);
        if (!until("holding Shift changes both skip icons and labels before a click", [&] {
            return skipButtons(5) && std::abs(player.position - 10) < .2;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".shift.png");
        shiftClick("back");
        if (!until("Shift-click skips back five seconds", [&] {
            return skipButtons(5) && std::abs(player.position - 5) < .2;
        })) return false;
        shiftClick("forward");
        if (!until("Shift-click skips forward five seconds", [&] {
            return skipButtons(5) && std::abs(player.position - 10) < .2;
        })) return false;
        shiftKey(false);
        if (!until("releasing Shift restores ten-second skips", [&] { return skipButtons(10); })) return false;
        if (!until("numeric episode order, no subfolders", [&] {
            return player.episodes == QStringList{"Episode 2.mkv", "Episode 10.mkv"} && player.episode == 0;
        })) return false;
        const auto beforeSidebar = video->size();
        auto *pictureArea = item("videoViewport");
        player.chooseAspect(6);
        if (!until("square picture before sidebar", [&] { return pictureFits(1); })) return false;
        click(item("episodesButton"), .5);
        auto *left = item("leftPanel");
        if (!waitForSlide("left sidebar moves video and controls together with a stable backing", [&] {
            return left && left->opacity() > 0 && left->opacity() < 1 && pictureArea->x() > 0
                && pictureArea->x() == rail->x() && video->size() == beforeSidebar;
        })) return false;
        if (!until("episodes dock beside video and controls and clear stale feedback", [&] {
            return left->opacity() == 1 && left->height() == root.height() && left->width() == 281
                && rail->x() == left->width() && rail->width() + rail->x() == root.width()
                && video->width() == rail->width() && video->height() == rail->y()
                && item("episodeList")->isVisible() && !feedback->isVisible() && pictureFits(1);
        })) return false;
        player.chooseAspect(0);
        for (const auto size : {QSize(320,200), QSize(398,255), QSize(800,546)}) {
            window.resize(size);
            if (!until("episode header fits beside its actions and a row stays visible", [&] {
                auto *heading = item("episodesTitle");
                auto *actions = item("episodeActions");
                auto *chapters = item("chaptersTab");
                return heading && actions && heading->isVisible() && heading->width() >= heading->implicitWidth()
                    && chapters && chapters->isVisible() && chapters->width() >= chapters->implicitWidth()
                    && heading->x() + heading->width() + 8 <= chapters->x()
                    && chapters->x() + chapters->width() <= actions->x() && rail->width() >= 320
                    && actions->x() + actions->width() <= actions->parentItem()->width()
                    && item("episodeList")->height() >= 52;
            })) return false;
        }
        pointer(video, .5, QEvent::MouseMove);
        if (!output.isEmpty()) capture().save(output + ".episodes.png");
        click(item("chaptersTab"), .5);
        if (!until("chapters tab follows the current time", [&] {
            return item("episodeList")->property("count") == 3 && item("episodeList")->property("currentIndex") == 2;
        })) return false;
        processSmokeEvents();
        if (!output.isEmpty()) capture().save(output + ".chapters.png");
        auto *search = item("episodeSearch");
        search->setProperty("text", "Middle");
        if (!until("chapters search filters by title", [&] { return item("episodeList")->property("count") == 1; })) return false;
        auto *chapterList = item("episodeList");
        const auto chapterPoint = chapterList->mapToScene(QPointF(70, 20));
        mouse(chapterPoint, QEvent::MouseButtonPress, Qt::LeftButton);
        mouse(chapterPoint, QEvent::MouseButtonRelease, Qt::NoButton);
        if (!until("choosing a filtered chapter seeks and keeps the panel open", [&] {
            return left->isEnabled() && std::abs(player.position - 4.) < .2;
        })) return false;
        click(item("episodesTitle"), .5);
        player.seek(10);
        if (!until("switching back restores the folder list", [&] {
            return item("episodeList")->property("count") == 2 && search->property("text").toString().isEmpty()
                && std::abs(player.position - 10.) < .2;
        })) return false;
        search->forceActiveFocus();
        keyPress(Qt::Key_Up, fineSpeed);
        if (!until("episode search keeps Alt+Shift+Up from changing speed", [&] { return speedIs(1); })) return false;
        if (loopKey() || player.abLoop.pending()) { qCritical("FAIL L marks a loop while the episode search has the keys"); return false; }
        qInfo("PASS L leaves the loop alone while the episode search has the keys");
        keyPress(Qt::Key_Space);
        keyPress(Qt::Key_Left);
        if (!until("visible episode search keeps Space and Left", [&] {
            return search->property("text") == " " && search->property("cursorPosition") == 0 &&
                player.paused && std::abs(player.position - 10) < .2;
        })) return false;
        search->setProperty("text", "");
        click(video, .8);
        if (!until("outside click dismisses episodes and restores playback focus", [&] {
            return !item("episodeList")->isVisible() && window.activeFocusItem() == video
                && rail->x() == 0 && video->size() == beforeSidebar;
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
                if (!closeTools()) return false;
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
        player.chooseAspect(2);
        if (!until("PiP refits to 4:3 while paused", [&] {
            return window.size() == QSize(400,300) && player.paused && pictureFits(4./3);
        })) return false;
        player.chooseAspect(0);
        if (!until("PiP returns to file dimensions", [&] { return window.size() == QSize(400,225); })) return false;
        click(item("play"), .5);
        if (!until("PiP play uses compact card", [&] {
            return !player.paused && card("play", "Playing") && feedback->position() == QPointF(10,48)
                && feedback->height() < 40;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".pip.png");
        {
            auto &loop = player.abLoop;
            if (!loopKey() || !until("L marks a loop start in PiP", [&] {
                return loop.pending() && card("loop", "Loop start · " + player.navigation.timestamp(loop.start()));
            })) return false;
            if (!until("PiP plays past the loop start", [&] { return player.position > loop.start() + .6; }) || !loopKey() ||
                !until("L loops in PiP", [&] {
                return loop.looping() && card("loop", "Looping " + player.navigation.timestamp(loop.start()) + "–" + player.navigation.timestamp(loop.end()));
            })) return false;
            if (!loopKey() || !until("L clears the loop in PiP", [&] { return !loop.looping() && card("loop", "Loop cleared"); })) return false;
        }
        click(item("play"), .5);
        if (!until("PiP pause uses compact card", [&] { return player.paused && card("pause", "Paused"); })) return false;
        {
            auto *track = item("progressTrack");
            if (!track) return false;
            const auto saved = qualityPrefs->property("controller");
            for (const int thickness : {14, 2}) {
                auto changed = saved.toMap();
                changed["thickness"] = thickness;
                qualityPrefs->setProperty("controller", changed);
                if (!until("PiP timeline follows the progress height setting", [&] {
                    return track->height() == thickness;
                })) return false;
            }
            qualityPrefs->setProperty("controller", saved);
        }
        {
            const auto shown = [&](const char *name) { auto *button = item(name); return button && button->isVisible(); };
            const auto allowed = {"previous", "back", "forward", "next", "volumeButton", "audioButton", "ccButton"};
            if (!until("narrow PiP keeps skip and volume and leaves out the wider buttons", [&] {
                return shown("back") && shown("forward") && shown("volumeButton") && shown("pipButton")
                    && !shown("previous") && !shown("next") && !shown("audioButton") && !shown("ccButton");
            })) return false;
            window.resize(880, 495);
            const auto wide = [&] {
                for (const auto *name : allowed) if (!shown(name)) return false;
                return shown("play") && shown("pipButton") && !shown("episodesButton") && !shown("fullButton");
            };
            if (!until("wide PiP shows every button Settings allows that works in PiP", wide)) return false;
            if (!output.isEmpty()) capture().save(output + ".pip-buttons.png");
            const auto saved = qualityPrefs->property("controller");
            auto changed = saved.toMap();
            for (const auto *key : {"previous", "skip", "volume", "audio", "cc"}) changed[key] = false;
            qualityPrefs->setProperty("controller", changed);
            if (!until("PiP hides the buttons that Settings turns off", [&] {
                for (const auto *name : allowed) if (shown(name)) return false;
                return shown("play") && shown("pipButton");
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".pip-allowed.png");
            qualityPrefs->setProperty("controller", saved);
            if (!until("PiP brings the buttons back with the setting", wide)) return false;
            window.resize(400, 225);
            if (!until("PiP returns to its default size", [&] { return window.size() == QSize(400, 225); })) return false;
        }
        {
            const QPointF point = video->mapToScene({video->width() * .5, video->height() * .35});
            for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent event(type, point, point, window.mapToGlobal(point), Qt::RightButton,
                                  type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&window, &event);
            }
            auto *menu = root.findChild<QObject *>("playbackMenu");
            const auto off = [&](const char *name) { auto *row = item(name); return row && !row->isEnabled(); };
            if (!menu || !until("right click in PiP opens the playback menu inside the window", [&] {
                auto *bg = menu->property("background").value<QQuickItem *>();
                return menu->property("opened").toBool() && root.property("compact").toBool()
                    && bg && root.boundingRect().contains(bg->mapRectToScene(bg->boundingRect()))
                    && item("menuJump") && item("menuJump")->isEnabled()
                    && off("menuEpisodes") && off("menuClip");
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".pip-menu.png");
            if (!openSubtitleMenu() || !off("menuVisualSync") || !item("menuFindSubtitles")->isEnabled()) return false;
            if (!output.isEmpty()) capture().save(output + ".pip-subtitles.png");
            keyPress(Qt::Key_Escape);
            if (!until("Escape closes Subtitles and leaves the PiP menu open", [&] {
                return menu->property("opened").toBool() && !item("menuVisualSync")->isVisible();
            })) return false;
            // Qt opens a submenu 225 ms after the pointer reaches its row, which must not bring this one back.
            QElapsedTimer closed;
            closed.start();
            bool back = false;
            if (!until("Subtitles stays closed after Escape", [&] {
                back = back || item("menuVisualSync")->isVisible() || !menu->property("opened").toBool();
                return !back && closed.elapsed() > 300;
            })) return false;
            pointer(item("menuJump"), .5, QEvent::MouseMove);
            pointer(item("menuSubtitles"), .5, QEvent::MouseMove);
            if (!until("the pointer opens Subtitles without a click", [&] { return item("menuVisualSync")->isVisible(); })) return false;
            QMetaObject::invokeMethod(menu, "close");
            if (!until("PiP menu closes and PiP stays", [&] {
                return !menu->property("visible").toBool() && root.property("compact").toBool();
            })) return false;
        }
        {
            auto *style = qmlContext(&root)->contextProperty("ui").value<QObject *>();
            auto *bubble = picture->parentItem();
            auto *time = item("previewTime");
            auto *chapter = item("previewChapter");
            if (!style || !bubble || !time || !chapter) return false;
            const auto saved = qualityPrefs->property("appearance");
            pointer(timeline, .5, QEvent::MouseMove);
            for (const int mode : {2, 1}) {
                qualityPrefs->setProperty("appearance", QVariantMap{{"mode", mode}, {"selected", 3}});
                if (!until(mode == 2 ? "PiP thumbnail uses the dark theme" : "hovered PiP thumbnail follows the light theme", [&] {
                    if (!previewReady() || !chapter->isVisible() || style->property("mode").toInt() != mode) return false;
                    const auto footer = bubble->mapToScene({10, bubble->height() - 12}).toPoint();
                    return capture().pixelColor(footer).rgb() == style->property("panel").value<QColor>().rgb()
                        && time->property("color").value<QColor>().rgb() == style->property("text").value<QColor>().rgb()
                        && chapter->property("color").value<QColor>().rgb() == style->property("muted").value<QColor>().rgb();
                })) return false;
                if (!output.isEmpty()) capture().save(output + (mode == 2 ? ".pip-hover-dark.png" : ".pip-hover-light.png"));
            }
            pointer(video, .5, QEvent::MouseMove);
            qualityPrefs->setProperty("appearance", saved);
        }
        const QString trackNotice = QStringLiteral("Subtitles 2/3 · Spanish (Latin America) · SDH");
        window.resize(880, 495);
        emit player.indicatorRequested("cc", trackNotice, -1);
        if (!until("wide PiP shows the full subtitle track after a short notice", [&] {
            return card("cc", trackNotice) && feedbackMessage->property("lineCount").toInt() == 1;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".pip-track.png");
        window.resize(280, 158);
        if (!until("narrow PiP wraps the subtitle track within the window", [&] {
            return card("cc", trackNotice) && feedbackMessage->property("lineCount").toInt() == 2;
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".pip-track-small.png");
        player.cycleTrack(true);
        if (!until("narrow PiP shows the complete audio track", [&] {
            return card("audio", "Audio 1/2 · " + player.audioTracks.first().toMap()["label"].toString());
        })) return false;
        player.cycleTrack(true);
        if (!until("PiP shows the full commentary track after switching back", [&] {
            return card("audio", "Audio 2/2 · " + player.audioTracks.last().toMap()["label"].toString());
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".pip-audio.png");
        window.resize(400, 225);
        shiftKey(true);
        if (!until("PiP shows five-second skips while Shift is held", [&] { return skipButtons(5); })) return false;
        shiftKey(false);
        const auto hiddenControls = [&] {
            return !rail->isVisible() && !rail->isEnabled() && rail->y() == root.height() && timing("sub-pos", 100);
        };
        const auto shownControls = [&] {
            return rail->isVisible() && rail->isEnabled() && rail->y() + rail->height() == root.height();
        };
        const auto sliding = [&] {
            const double fraction = (root.height() - rail->y()) / rail->height();
            const double lift = fraction * (rail->height() + 8) * 100 / root.height();
            return rail->isVisible() && fraction > .1 && fraction < .9 && video->height() == root.height()
                && std::abs(qualityPrefs->property("clearance").toDouble() - lift) < .001
                && timing("sub-pos", 100 - lift);
        };
        // Track the actual paused SRT glyphs above the moving rail, excluding its icons.
        const auto captionBottom = [&] {
            const auto im = capture();
            for (int y = int(rail->y()) - 2; y >= im.height() / 2; --y)
                for (int x = im.width() / 4; x < 3 * im.width() / 4; ++x) {
                    const auto pixel = im.pixelColor(x, y);
                    if (pixel.red() > 200 && pixel.green() > 200 && pixel.blue() > 200) return y;
                }
            return -1;
        };
        player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
        if (!until("PiP subtitle switch shows the complete track name", [&] {
            return card("cc", "Subtitles 1/1 · " + player.subtitleTracks.first().toMap()["label"].toString());
        })) return false;
        player.seek(4);
        feedback->setProperty("detail", QStringLiteral("Chapter 2 · The journey back to the city begins after a long winter"));
        if (!until("PiP seek card fits a chapter name wider than its timestamp", [&] {
            return card("skipBack", "0:04 / 0:12") && feedbackChapter->isVisible()
                && !feedbackChapter->property("truncated").toBool()
                && feedbackChapter->width() > feedbackMessage->width()
                && feedbackChapter->y() + feedbackChapter->height() <= feedback->height();
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".pip-chapter.png");
        if (!until("paused PiP captions clear the rail", [&] {
            return player.paused && std::abs(player.position - 4) < .2 && !feedback->isVisible() && captionBottom() > 0;
        })) return false;
        const int raised = captionBottom();
        const auto leaveWindow = [&] {
            QEvent leave(QEvent::Leave);
            QCoreApplication::sendEvent(&window, &leave);
        };
        const auto enterWindow = [&] {
            const QPoint point(80, 60);
            QEnterEvent enter(point, point, window.mapToGlobal(point));
            QCoreApplication::sendEvent(&window, &enter);
        };
        // The idle timer also hides the controls, three seconds later. Check before
        // any events run, so slow frames can't make the slide miss a deadline.
        const auto hidesAtOnce = [&](const char *name) {
            const bool idle = root.property("controlsIdle").toBool();
            if (idle) qInfo("PASS %s", name);
            else qCritical("FAIL %s", name);
            return idle;
        };
        pointer(video, .4, QEvent::MouseMove);
        QElapsedTimer idleTime;
        leaveWindow();
        if (!hidesAtOnce("leaving PiP hides the controls without waiting for the idle timer")) return false;
        if (!waitForSlide("leaving PiP slides controls and subtitles down", [&] {
            return !rail->isEnabled() && sliding();
        })) return false;
        if (!until("PiP exit lowers paused subtitles", [&] {
            return hiddenControls() && captionBottom() > raised + rail->height() / 2;
        })) return false;
        enterWindow();
        if (!waitForSlide("entering PiP without a click or move slides controls up", sliding)) return false;
        if (!until("PiP entry restores raised captions", [&] {
            return shownControls() && std::abs(captionBottom() - raised) <= 1;
        })) return false;
        pointer(item("play"), .5, QEvent::MouseMove);
        if (!waitForSlide("PiP slides down with subtitles under a stationary cursor", sliding)) return false;
        if (!until("paused captions settle below the former PiP controls", [&] {
            return hiddenControls() && captionBottom() > raised + rail->height() / 2;
        })) return false;
        pointer(video, .4, QEvent::MouseMove);
        if (!waitForSlide("PiP movement slides controls and subtitles up together", sliding)) return false;
        if (!until("PiP restores the original raised caption position", [&] {
            return shownControls() && std::abs(captionBottom() - raised) <= 1;
        })) return false;
        idleTime.restart();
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
        pointer(timeline, .5, QEvent::MouseButtonPress);
        leaveWindow();
        if (!until("PiP keeps controls visible during a scrub outside", [&] {
            return rail->property("dragging").toBool() && shownControls();
        })) return false;
        mouse({timeline->mapToScene({timeline->width() / 2, 0}).x(), root.height() + 10},
              QEvent::MouseButtonRelease, Qt::NoButton);
        if (!hidesAtOnce("releasing the scrub outside PiP hides the controls without waiting for the idle timer")) return false;
        if (!until("PiP controls finish hiding after the scrub", hiddenControls)) return false;
        enterWindow();
        if (!until("PiP reopens after the scrub", shownControls)) return false;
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
            const auto area = window.screen()->availableGeometry();
            const int right = area.width() - window.width(), bottom = area.height() - window.height();
            const int midX = right / 2, midY = bottom / 2;
            // One uninterrupted drag. Keep the pointer relative to the original grab
            // even when snapping moves the window underneath it.
            const QPoint grab(130,80);
            mouse(grab, QEvent::MouseButtonPress, Qt::LeftButton);
            const auto moveHeld = [&](const char *name, QPoint proposed, QPoint expected) {
                mouse(window.mapFromGlobal(area.topLeft() + proposed + grab), QEvent::MouseMove, Qt::LeftButton);
                return until(name, [&] {
                    return item("pipMove")->property("pressed").toBool() &&
                        window.position() == area.topLeft() + expected && window.size() == QSize(400,225);
                });
            };
            if (!moveHeld("PiP moves freely at 21 points", {21,midY}, {21,midY}) ||
                !moveHeld("PiP snaps flush at 20 points while held", {20,midY}, {0,midY}) ||
                !moveHeld("PiP slides along the left edge", {5,midY+15}, {0,midY+15}) ||
                !moveHeld("PiP can drag past the edge without releasing", {-25,midY}, {-25,midY}) ||
                !moveHeld("PiP snaps on the way back", {-10,midY}, {0,midY}) ||
                !moveHeld("PiP breaks free inward", {24,midY}, {24,midY}) ||
                !moveHeld("PiP snaps flush right", {right-12,midY}, {right,midY}) ||
                !moveHeld("PiP snaps flush bottom", {midX,bottom-12}, {midX,bottom}) ||
                !moveHeld("PiP snaps flush top", {midX,12}, {midX,0}) ||
                !moveHeld("PiP snaps both axes at a corner", {right-10,10}, {right,0})) return false;
            mouse(grab + QPoint(-10,10), QEvent::MouseButtonRelease, Qt::NoButton);
            if (!until("PiP release leaves the flush position unchanged", [&] {
                return !item("pipMove")->property("pressed").toBool() && window.position() == area.topLeft() + QPoint(right,0);
            })) return false;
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
        // The preceding PiP scrub can end near EOF. Give the idle timer and
        // slide enough playing time even when the renderer is under load.
        player.seek(2);
        if (!until("fullscreen test starts away from EOF", [&] {
            return player.paused && std::abs(player.position - 2) < .2;
        })) return false;
        auto *full = root.findChild<QQuickItem *>("fullButton");
        if (!full) return false;
        click(full, .5);
        if (!until("fullscreen state", [&] { return root.property("fullscreen").toBool() && shownControls(); })) return false;
        shiftKey(true);
        if (!until("fullscreen shows five-second skips while Shift is held", [&] { return skipButtons(5); })) return false;
        shiftKey(false);
        if (!space() || !until("indicatorAvailableInFullscreen", [&] {
            return !player.paused && card("play", "Playing") && feedback->position() == QPointF(28,28);
        })) return false;
        const auto beforeAspect = player.position;
        player.chooseAspect(2);
        if (!until("fullscreen ratio change keeps playing", [&] {
            return !player.paused && player.position > beforeAspect && pictureFits(4./3);
        })) return false;
        player.chooseAspect(0);
        leaveWindow();
        if (root.property("controlsIdle").toBool()) return false;
        enterWindow();
        pointer(timeline, .65, QEvent::MouseMove);
        if (!waitForSlide("fullscreen slides controls and subtitles down during playback", sliding)) return false;
        if (!until("fullscreen playback hides controls and the stationary preview", [&] {
            return hiddenControls() && !picture->isVisible() && !player.paused;
        })) return false;
        if (!space() || !until("pause feedback leaves fullscreen controls hidden", [&] {
            return player.paused && card("pause", "Paused") && hiddenControls();
        })) return false;
        pointer(video, .5, QEvent::MouseMove);
        if (!waitForSlide("fullscreen slides controls and subtitles up while paused", sliding)) return false;
        if (!until("fullscreen movement restores controls", shownControls)) return false;
        root.setProperty("controlsIdle", true);
        if (!waitForSlide("fullscreen begins another slide", sliding)) return false;
        const auto interruptedY = rail->y();
        pointer(video, .6, QEvent::MouseMove);
        if (!waitForSlide("pointer reverses the slide from its current position", [&] {
            return rail->isEnabled() && rail->y() < interruptedY && rail->y() > root.height() - rail->height();
        })) return false;
        if (!until("reversed slide reaches the top", shownControls)) return false;
        {
            auto &loop = player.abLoop;
            if (!loopKey() || !space() || !until("fullscreen playback passes the loop start", [&] {
                return loop.pending() && !player.paused && player.position > loop.start() + .6;
            }) || !loopKey() || !until("L loops in fullscreen", [&] {
                return loop.looping() && card("loop", "Looping " + player.navigation.timestamp(loop.start()) + "–" + player.navigation.timestamp(loop.end()));
            })) return false;
            pointer(video, .5, QEvent::MouseMove);
            if (!until("fullscreen controls show the loop handles", [&] {
                return shownControls() && visualChild(timeline, "loopEndHandle")->isVisible();
            })) return false;
            auto *bar = visualChild(timeline, "loopEndMarker");
            const auto grip = bar->mapToScene({bar->width() / 2, bar->height() / 2});
            mouse(grip, QEvent::MouseButtonPress, Qt::LeftButton);
            QElapsedTimer held;
            held.start();
            bool shown = true;
            const bool waited = until("holding a loop handle still keeps the fullscreen controls up", [&] {
                shown = shown && shownControls();
                return held.elapsed() > 4000;
            });
            mouse(grip, QEvent::MouseButtonRelease, Qt::NoButton);
            if (!waited || !shown) { qCritical("FAIL the fullscreen controls hid under a held loop handle"); return false; }
            if (!loopKey() || !until("L clears the loop in fullscreen", [&] { return !loop.looping() && card("loop", "Loop cleared"); }) ||
                !space() || !until("fullscreen pauses after the loop", [&] { return player.paused; })) return false;
            pointer(video, .5, QEvent::MouseMove);
            if (!until("fullscreen controls stay up after the loop", shownControls)) return false;
        }
        click(full, .5);
        if (!until("exit fullscreen restores windowed subtitle position", [&] {
            return window.windowState() == Qt::WindowNoState && shownControls() && timing("sub-pos", 100);
        })) return false;
        player.chooseTrack(false, 0);
        player.seek(6);
        if (!until("seek before episode switch", [&] { return std::abs(player.position - 6.) < .2; })) return false;
#include "NavigationChecks.inc"
#include "ABLoopChecks.inc"
        qualityPrefs->setProperty("rememberAspect", true);
        player.chooseAspect(2);
        click(item("next"), .5);
        if (!until("nextFileIndicator", [&] { return card("next", "2/2 · Episode 10.mkv"); })) return false;
        if (!until("next episode advances after paused switch and clears timing", [&] {
            return player.episode == 1 && player.position > .08 && !player.paused && player.audioDelay == 0 && player.subtitleDelay == 0
                && item("previous")->isEnabled() && !item("next")->isEnabled() && orientedVideo()
                && player.aspectIndex == 0 && pictureFits(16./9);
        })) return false;
        if (!until("the next file opens without the loop or its ends in mpv", [&] {
            return loopEnginesOff() && !player.abLoop.pending() && !player.abLoop.looping() && !visualChild(timeline, "loopBand")->isVisible() &&
                !visualChild(timeline, "loopStartMarker")->isVisible() && !visualChild(timeline, "loopEndHandle")->isVisible();
        })) return false;
        player.stepEpisode(1);
        if (!until("last file boundary", [&] { return card("next", "Last file in this folder"); })) return false;
        click(item("previous"), .5);
        if (!until("previousFileIndicator", [&] { return card("previous", "1/2 · Episode 2.mkv"); })) return false;
        if (!until("reopen restores position, bookmarks, audio, timing and captions off", [&] {
            return player.aspectIndex == 2 && pictureFits(4./3)
                && player.duration > 5 && std::abs(player.position-player.duration*.5) < .4
                && player.navigation.bookmarks().size() == 2 && player.audioTracks.size() == 2
                && player.audioTracks.last().toMap()["selected"].toBool() && timing("audio-delay", .1)
                && !player.subtitleTracks.isEmpty() && !player.subtitleTracks.first().toMap()["selected"].toBool();
        })) return false;
        player.chooseAspect(0);
        if (!PlaybackStore().load(originalFile).aspectRatio.isEmpty()) return false;
        qualityPrefs->setProperty("rememberAspect", false);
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
        {
            // The prompt covers the player, so the wheel leaves the volume alone.
            const int volume = player.volume();
            const auto center = video->mapToScene(video->boundingRect().center());
            QWheelEvent notch(center, window.mapToGlobal(center), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(&window, &notch);
            processSmokeEvents();
            if (player.volume() != volume) { qCritical() << "FAIL the wheel changed the volume behind the next-file prompt" << player.volume(); return false; }
            qInfo("PASS the wheel leaves the volume alone behind the next-file prompt");
        }
        {
            // The modal prompt must not pin picture in picture in place or stop it resizing.
            const auto normalSize = window.size();
            QMetaObject::invokeMethod(&root, "toggleCompact");
            auto *handles = item("promptPipHandles");
            auto *card = prompt->property("background").value<QQuickItem *>();
            auto *keys = prompt->property("contentItem").value<QQuickItem *>();
            const auto promptKeys = [&] {
                auto *focused = window.activeFocusItem();
                return focused && (focused == keys || keys->isAncestorOf(focused));
            };
            if (!handles || !card || !keys || !until("the next-file prompt stays up in PiP above its own handles", [&] {
                return root.property("pip").toBool() && prompt->property("opened").toBool() &&
                    handles->parentItem() && handles->isVisible() && promptKeys();
            })) return false;
            const bool wayland = QGuiApplication::platformName().startsWith("wayland");
            const auto start = window.position();
            // Between the top edge's resize strip and the prompt card.
            drag({root.width() / 2, 9}, {-40, 30});
            if (!wayland && !until("PiP moves from the picture while the next-file prompt is open", [&] {
                return window.position() == start + QPoint(-40, 30) && promptKeys();
            })) return false;
            // A small PiP is mostly prompt, so its card moves the window too.
            const auto moved = window.position();
            // Keep moving away from the screen edges, where PiP snaps.
            drag(card->mapToScene({6, card->height() / 2}), {-30, 20});
            if (!wayland && !until("PiP moves from the prompt card", [&] {
                return window.position() == moved + QPoint(-30, 20) && promptKeys();
            })) return false;
            const auto size = window.size();
            drag({root.width() - 3, root.height() - 3}, {48, 27});
            if (!until("PiP corner resizes while the next-file prompt is open", [&] {
                // The prompt dims the picture, so check the aspect on the window itself.
                return window.width() > size.width() && std::abs(double(window.width()) / window.height() - 16. / 9) < .02 &&
                    promptKeys();
            })) return false;
            auto *check = prompt->findChild<QQuickItem *>("rememberNextFile");
            click(check, .25);
            if (!until("the prompt's controls still take clicks above the PiP handles", [&] {
                return check->property("checked").toBool();
            })) return false;
            click(check, .25);
            QMetaObject::invokeMethod(&root, "toggleCompact");
            if (!until("leaving PiP takes its handles off the prompt layer", [&] {
                return !root.property("compact").toBool() && window.size() == normalSize &&
                    !handles->parentItem() && prompt->property("opened").toBool() && !check->property("checked").toBool();
            })) return false;
        }
        auto *remember = prompt->findChild<QQuickItem *>("rememberNextFile");
        if (!until("next-file checkbox starts clear and fits its label", [&] {
            auto *box = remember ? remember->property("indicator").value<QQuickItem *>() : nullptr;
            return prompt->property("opened").toBool() && box && box->isVisible() &&
                box->size() == QSizeF(14,14) && !remember->property("checked").toBool();
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".prompt.png");
        click(remember, .25);
        if (!until("clicking the remember label toggles the checkbox", [&] {
            return remember->property("checked").toBool();
        })) return false;
        player.seek(10);
        player.respondToNext(true, true);
        if (!until("seeking invalidates prompt and stale remembered decision", [&] {
            return player.nextFile.isEmpty() && !prompt->property("visible").toBool() && player.episode == 0 &&
                player.videoPolicy() == "ask" && std::abs(player.position - 10) < .2;
        })) return false;
        player.togglePause();
        if (!until("reaching EOF again prompts with a fresh decision", [&] {
            return !player.nextFile.isEmpty() && prompt->property("opened").toBool() &&
                !remember->property("checked").toBool();
        })) return false;
        keyPress(Qt::Key_P);
        if (!until("P at folder start preserves prompt", [&] {
            return !player.nextFile.isEmpty() && card("previous", "First file in this folder");
        })) return false;
        // Loading the next file clears what the prompt shows while it fades out. Record its text then.
        auto *message = prompt->findChild<QObject *>("nextMessage");
        QStringList closing;
        const auto watchClosing = QObject::connect(&player, &Playback::tracksChanged, &window, [&] {
            if (prompt->property("visible").toBool())
                closing << remember->property("text").toString() << message->property("text").toString();
        });
        keyPress(Qt::Key_N);
        const bool stepped = until("N at EOF clears prompt and starts new clock", [&] {
            return player.episode == 1 && player.nextFile.isEmpty() && !prompt->property("visible").toBool() &&
                player.position > .1 && !player.paused && player.videoPolicy() == "ask";
        });
        QObject::disconnect(watchClosing);
        if (!stepped) return false;
        bool kept = !closing.isEmpty();
        for (qsizetype i = 0; i + 1 < closing.size(); i += 2)
            kept = kept && closing[i] == "Remember for videos" && closing[i + 1].contains("Episode 10.mkv");
        if (!kept) {
            qCritical() << "FAIL the next-file prompt changed its text while closing" << closing;
            return false;
        }
        qInfo("PASS the next-file prompt keeps its video wording and file name while it closes");
        if (!keyPress(Qt::Key_Space) || !until("Space reaches the player once the prompt closes", [&] { return player.paused; }))
            return false;
        player.togglePause();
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
        // The settings and search checks can use up the 12-second video.
        // Leave frames for mpv to apply both ratios and, later, for the clip export.
        const auto playFromMiddle = [&](const char *name) {
            if (player.paused) player.togglePause();
            player.seek(4);
            return until(name, [&] { return !player.paused && player.position > 4 && player.position < 6; });
        };
        if (!playFromMiddle("video plays from the middle before the playback menu")) return false;
        rightClickViewport();
        auto *menu = root.findChild<QObject *>("playbackMenu");
        if (!menu || !until("right click opens an undimmed playback menu inside the window", [&] {
            auto *bg = menu->property("background").value<QQuickItem *>();
            return menu->property("opened").toBool() && !menu->property("dim").toBool()
                && bg && root.boundingRect().contains(bg->mapRectToScene(bg->boundingRect()))
                && item("menuJump") && item("menuHelp")
                && item("menuScreenshot") && item("menuScreenshot")->isVisible() && item("menuScreenshot")->isEnabled()
                && item("menuEqualizer") && item("menuEqualizer")->isVisible() && item("menuEqualizer")->isEnabled()
                && !toggle->property("enabled").toBool();
        })) return false;
        auto *speedMenu = item("menuSpeed");
        if (!speedMenu || !speedMenu->isVisible()) return false;
        player.setSpeed(.998);
        if (!until("the playback menu shows the current speed", [&] {
            return speedMenu->property("text").toString().contains("0.998×");
        })) return false;
        openSubmenu(speedMenu);
        if (!until("the speed submenu offers normal speed", [&] {
            auto *normal = visualChild(content, "menuNormalSpeed");
            return normal && normal->isVisible();
        })) return false;
        click(visualChild(content, "menuNormalSpeed"), .5);
        if (!until("reset speed from the menu", [&] { return !menu->property("visible").toBool() && speedIs(1); })) return false;
        rightClickViewport();
        if (!until("reopen playback menu after speed reset", [&] { return menu->property("opened").toBool(); })) return false;
        auto *aspectMenu = item("menuAspect");
        if (!aspectMenu || !aspectMenu->isVisible() || !aspectMenu->isEnabled()) return false;
        for (int index : {2, 0}) {
            openSubmenu(aspectMenu);
            QQuickItem *choice = nullptr;
            if (!until("aspect submenu marks the current ratio", [&] {
                auto *original = visualChild(content, "menuAspect_0");
                auto *standard = visualChild(content, "menuAspect_2");
                choice = index ? standard : original;
                return original && standard && choice->isVisible() && standard->property("text") == "4:3" &&
                    original->property("checked").toBool() == (index == 2) &&
                    standard->property("checked").toBool() == (index == 0);
            })) return false;
            if (!output.isEmpty() && index) capture().save(output + ".aspect.png");
            click(choice, .5);
            if (!until("context menu applies 4:3 and restores Default", [&] {
                return !menu->property("visible").toBool() && player.aspectIndex == index && pictureFits(index ? 4./3 : 16./9);
            })) return false;
            rightClickViewport();
            if (!until("reopen playback menu", [&] { return menu->property("opened").toBool(); })) return false;
        }
        {
            // Export clip > Last 10 seconds > a format saves straight to the clips folder.
            auto &clips = *qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            auto *prefs = qmlContext(&root)->contextProperty("prefs").value<QObject *>();
            QTemporaryDir folder;
            if (!folder.isValid() || !prefs) return false;
            prefs->setProperty("clipFolder", folder.filePath("Clips"));
            if (!playFromMiddle("video plays from the middle before clip export")) return false;
            auto *clipRow = item("menuClip");
            if (!clipRow || !clipRow->isVisible() || !clipRow->isEnabled()) return false;
            openSubmenu(clipRow);
            QQuickItem *lastRow = nullptr;
            if (!until("export clip submenu offers ranges and the editor", [&] {
                lastRow = visualChild(content, "menuClip_last10");
                auto *custom = visualChild(content, "menuClipCustom");
                auto *lineRow = visualChild(content, "menuClip_line");
                return lastRow && lastRow->isVisible() && lastRow->isEnabled() && custom && custom->property("text") == "Custom…" &&
                    lineRow && lineRow->isEnabled();
            })) return false;
            openSubmenu(lastRow);
            QQuickItem *joined = nullptr;
            // Click only once the third level has finished opening, as a pointer would reach it.
            if (!until("last 10 seconds offers every output of the file", [&] {
                joined = visualChild(content, "menuClip_last10_0");
                auto *formats = joined ? joined->property("menu").value<QObject *>() : nullptr;
                return joined && joined->isVisible() && visualChild(content, "menuClip_last10_3") &&
                    joined->property("text") == "Video + audio · one file" && formats && formats->property("opened").toBool();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".clip-menu.png");
            pointer(joined, .5, QEvent::MouseMove);
            click(joined, .5);
            if (!until("a format from the menu exports to the clips folder without the editor", [&] {
                return !menu->property("visible").toBool() && !clips.isEditing() && !clips.running() &&
                    clips.property("output").toString().startsWith(QDir(folder.filePath("Clips")).path()) &&
                    !player.paused;
            })) {
                qCritical() << clips.property("error") << clips.property("output") << "menu" << menu->property("visible")
                            << "editing" << clips.isEditing() << "running" << clips.running() << "paused" << player.paused
                            << "item" << joined->isVisible() << joined->isEnabled() << joined->mapRectToScene(joined->boundingRect())
                            << "window" << window.size();
                return false;
            }
            auto *status = item("clipStatus");
            if (!status || !until("a saved clip reports itself with a pill above the controls", [&] {
                return status->isVisible() && item("clipStatusMain")->property("text") == "Clip saved · Show" &&
                    status->mapToScene({}).y() + status->height() <= item("rail")->mapToScene({}).y();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".clip-saved.png");
            player.sleep.choose(SleepTimer::Episodes1);
            if (!until("sleep warning sits above the clip controls", [&] {
                auto *warning = item("sleepWarning");
                return warning && warning->isVisible() && status->isVisible() &&
                    warning->mapRectToScene(warning->boundingRect()).bottom() <= status->mapToScene({}).y();
            })) return false;
            player.sleep.clear();
            click(item("clipStatusClose"), .5);
            if (!until("dismissing the clip pill hides it", [&] {
                return !status->isVisible() && clips.property("output").toString().isEmpty();
            })) return false;
            prefs->setProperty("clipFolder", QString());
            rightClickViewport();
            if (!until("reopen playback menu after a one-click clip", [&] { return menu->property("opened").toBool(); })) return false;
        }
        {
            // The loop command names the next step of the cycle.
            auto &loop = player.abLoop;
            auto *command = item("menuLoop");
            const bool wasPaused = player.paused;
            player.seek(2);
            if (player.paused) player.togglePause();
            for (const QString text : {"Mark loop start", "Mark loop end", "Clear loop"}) {
                if (!until("the playback menu names the next loop step", [&] {
                    return menu->property("opened").toBool() && command && command->isVisible() && command->isEnabled() &&
                        command->property("text") == text;
                })) return false;
                if (loop.pending() && !until("playback passes the loop start", [&] { return player.position > loop.start() + .3; })) return false;
                click(command, .5);
                if (!until("the playback menu advances the loop", [&] {
                    return !menu->property("visible").toBool() &&
                        (text == "Mark loop start" ? loop.pending() : text == "Mark loop end" ? loop.looping() : !loop.pending() && !loop.looping());
                })) return false;
                rightClickViewport();
            }
            if (player.paused != wasPaused) player.togglePause();
            if (!until("reopen playback menu after the loop", [&] { return menu->property("opened").toBool(); })) return false;
        }
        pointer(item("menuJump"), .5, QEvent::MouseMove);
        if (!until("playback menu highlights navigation on hover", [&] {
            return item("menuJump")->property("highlighted").toBool();
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".menu.png");
        click(item("menuHelp"), .5);
        auto *help = root.findChild<QObject *>("shortcutsPopup");
        if (!help || !until("menu opens shortcut help and blocks playback keys", [&] {
            return !menu->property("visible").toBool() && help->property("visible").toBool()
                && !toggle->property("enabled").toBool();
        })) return false;
        if (loopKey() || player.abLoop.pending()) { qCritical("FAIL L marks a loop behind the shortcut sheet"); return false; }
        qInfo("PASS L leaves the loop alone behind the shortcut sheet");
        auto *list = item("shortcutList");
        auto *done = item("closeShortcuts");
        const auto beforeHelp = window.size();
        window.resize(980, 960);
        if (!until("wide shortcut sheet uses platform keys and two columns", [&] {
            return list && done && help->property("opened").toBool() && help->property("wide").toBool()
#ifdef Q_OS_MACOS
                && help->property("primary").toString() == QStringLiteral("⌘ ")
#else
                && help->property("primary").toString() == "Ctrl+"
#endif
                && list->width() > 660 && done->isVisible();
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".shortcuts.png");
        window.resize(420, 470);
        if (!until("compact shortcut sheet scrolls with its close button above the list", [&] {
            return !help->property("wide").toBool() && list->width() < 400 &&
                list->property("contentHeight").toReal() > list->height() && done->isVisible() &&
                done->mapToScene({0, done->height()}).y() <= list->mapToScene({0, 0}).y();
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".shortcuts-compact.png");
        click(done, .5);
        window.resize(beforeHelp);
        if (!until("shortcut help releases the modal overlay before the next click", [&] {
            return !help->property("visible").toBool() && toggle->property("enabled").toBool();
        })) return false;
#include "HistoryChecks.inc"
#include "EmptyHistoryChecks.inc"
#include "WhatsNewChecks.inc"
#include "HistoryCardsChecks.inc"
#include "MediaKeyChecks.inc"
        // A build made from source says so, and only such a build does.
        const QString appName = AppIcon::devBuild() ? "Player Dev" : "Player";
#ifdef Q_OS_LINUX
        if (!until("the window uses this build's Linux launcher", [&] {
            return QGuiApplication::desktopFileName() == (AppIcon::devBuild() ? "player-dev" : "player");
        })) return false;
#endif
        if (!until("an idle window carries the app's name", [&] {
            return !player.loaded && window.title() == appName && QGuiApplication::applicationDisplayName() == appName;
        })) return false;
        player.open(originalFile);
        if (!until("video from home", [&] { return player.loaded && player.hasVideo && player.episode == 0; })) return false;
#ifdef Q_OS_MACOS
#include "MacMenuChecks.inc"
#endif
#include "PlaybackKeysChecks.inc"
#include "WheelVolumeChecks.inc"
#include "SettingsSaveChecks.inc"
#include "IdleCursorChecks.inc"
        {
            // The press that gives the keys back shares the picture with the double click.
            const auto center = video->mapToScene(video->boundingRect().center());
            const auto doubleClick = [&] {
                for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease})
                    mouse(center, type, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton);
            };
            doubleClick();
            if (!until("a double click on the picture still enters fullscreen", [&] { return root.property("fullscreen").toBool(); })) return false;
#ifdef Q_OS_MACOS
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen ends after the double click check", [&] { return !root.property("fullscreen").toBool(); })) return false;
#else
            // Off macOS a full-screen History would have no title bar to close the window with.
            const auto fullscreenHistory = [&](const char *name) {
                player.showHistory();
                if (!until(name, [&] {
                    return !player.loaded && !root.property("compact").toBool() &&
                        window.windowState() != Qt::WindowFullScreen && item("historyHome")->isVisible();
                })) return false;
                player.open(originalFile);
                return until("video again after a full-screen History", [&] { return player.loaded && player.hasVideo; });
            };
            if (!fullscreenHistory("History leaves fullscreen")) return false;
            QMetaObject::invokeMethod(&root, "toggleFullscreen");
            if (!until("fullscreen again for PiP", [&] { return root.property("fullscreen").toBool(); })) return false;
            QMetaObject::invokeMethod(&root, "toggleCompact");
            if (!until("PiP from fullscreen", [&] { return root.property("compact").toBool(); })) return false;
            if (!fullscreenHistory("History from PiP doesn't return to fullscreen")) return false;
#endif
        }
        {
            const auto *picture = qobject_cast<VideoSurface *>(video);
            const auto whole = [&] {
                const auto ratio = window.effectiveDevicePixelRatio();
                return picture->framebuffer == QSize(int(video->width() * ratio), int(video->height() * ratio));
            };
            // mpv scales the picture in textures with 16 bits per channel. Nothing else here uses those.
            const auto scalingTextures = [&] {
                gl.makeCurrent(&surface);
                int count = 0;
                for (GLuint id = 1; id < 4096; ++id) {
                    if (!functions->glIsTexture(id)) continue;
                    GLint red = 0;
                    functions->glBindTexture(GL_TEXTURE_2D, id);
                    if (functions->glGetError() != GL_NO_ERROR) continue;
                    gl.extraFunctions()->glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_RED_SIZE, &red);
                    count += red == 16;
                }
                functions->glBindTexture(GL_TEXTURE_2D, 0);
                return count;
            };
            if (!picture || !until("a video has a framebuffer of its size", whole)) return false;
            const bool scales = scalingTextures() > 0;
            qInfo("mpv holds %d scaling textures", scalingTextures());
            if (!scales && !softwareVideo && scale() == highScale) { qCritical("FAIL a High Quality video is scaled in textures"); return false; }
            player.showHistory();
            if (!until("History releases the video framebuffer", [&] {
                return item("historyHome")->isVisible() && picture->framebuffer == QSize(1, 1);
            })) return false;
            // Resizing with nothing open must not bring it back.
            const auto size = window.size();
            window.resize(size + QSize(40, 30));
            frame();
            if (picture->framebuffer != QSize(1, 1)) { qCritical() << "FAIL History resized the video framebuffer" << picture->framebuffer; return false; }
            window.resize(size);
            if (scales && !until("History frees mpv's scaling textures", [&] { return !scalingTextures(); })) return false;
            player.open(originalFile);
            const auto waiting = capture().pixelColor(int(video->width() / 2), int(video->height() / 4));
            if (player.loaded || !whole() || waiting != QColor(Qt::black)) {
                qCritical() << "FAIL a file opens to black, not to the last file's picture" << player.loaded << picture->framebuffer << waiting;
                return false;
            }
            if (!until("the video framebuffer returns with the picture", [&] {
                return player.loaded && player.hasVideo && whole() && orientedVideo();
            })) return false;
        }
        click(pip, .5);
        if (!until("enter PiP before audio", [&] { return root.property("compact").toBool(); })) return false;
        {
            // The window-drag area covers the picture here, so the press lands on it.
            timeline->forceActiveFocus();
            const auto center = video->mapToScene({video->width() / 2, video->height() / 3});
            mouse(center, QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(center, QEvent::MouseButtonRelease, Qt::NoButton);
            const bool paused = player.paused;
            if (!until("a press on the picture in PiP gives the keys back", [&] { return !timeline->hasActiveFocus(); }) ||
                !keyPress(Qt::Key_Space) || !until("Space works in PiP after a press", [&] { return player.paused != paused; }))
                return false;
            player.togglePause();
        }
        player.open(QFileInfo(originalFile).dir().filePath("Season 2/Audio only.m4a"));
        if (!until("audio exits video PiP and offers the mini player", [&] {
            return player.loaded && player.audioOnly() && pip->isEnabled() && pip->property("label") == "Mini player" &&
                !cycleAspect->property("enabled").toBool() && !aspectMenu->isEnabled() &&
                !root.property("canSaveScreenshot").toBool() && !item("menuScreenshot")->isEnabled() &&
                !root.property("compact").toBool() && player.position > .1 && window.size() == QSize(800,546);
        })) return false;
        player.requestPreview(2);
        if (!until("audio rejects video preview", [&] { return player.preview.isEmpty(); })) return false;
#include "AudioChecks.inc"
        player.open(QFileInfo(originalFile).dir().filePath("Season 2/Episode 1.mkv"));
        if (!until("video replaces the audio scene and restores decoded pixels", [&] {
            return player.loaded && player.episode == 1 && player.hasVideo && !item("audioPresentation") && orientedVideo();
        })) return false;
        if (!finish() || !until("middle file prompts for the next episode", [&] {
            return player.nextFile == "Intro.mkv" && prompt->property("opened").toBool() &&
                remember->property("text") == "Remember for videos" && player.audioPolicy() == "always";
        })) return false;
        click(remember, .25);
        if (!remember->property("checked").toBool()) return false;
        keyPress(Qt::Key_P);
        if (!until("P plays the previous file without remembering a decision", [&] {
            return player.title == "Audio only.m4a" && player.loaded && !player.paused && player.position > .1 &&
                player.nextFile.isEmpty() && !prompt->property("visible").toBool() && player.videoPolicy() == "ask" &&
                item("audioVisualizer") && item("audioVisualizer")->property("style") == "jellyfish" &&
                item("audioTitle")->property("text") == "Audio only" && !item("audioCover")->isVisible();
        })) return false;
        player.setAudioPolicy("history");
        const auto audioSize = window.size();
        click(pip, .5);
        if (!until("enter mini player before returning to History", [&] { return root.property("miniPlayer").toBool(); }) ||
            !finish() || !until("history policy restores the full window on completion", [&] {
                return item("historyHome")->isVisible() && !root.property("compact").toBool() &&
                    window.size() == audioSize && !window.flags().testFlag(Qt::WindowStaysOnTopHint);
            })) return false;
#include "AudioHistoryChecks.inc"
        qualityPrefs->powerSourceChanged(true);
        qualityPrefs->powerSourceChanged(false);
        if (feedback->isVisible() || scale() != highScale) return false;
        qInfo("PASS automatic power changes apply silently in History");
#include "MiniPlayerChecks.inc"
        player.setAudioPolicy("never");
        player.open(originalFile);
        if (!until("video keeps asking while audio stops", [&] {
            return player.loaded && player.hasVideo && player.episode == 0 && player.position > .1;
        }) || !finish() || !until("video completion asks again", [&] {
            return prompt->property("opened").toBool() && !remember->property("checked").toBool();
        })) return false;
        click(remember, .25);
        keyPress(Qt::Key_Escape);
        if (!until("Escape remembers a return to History for video alone", [&] {
            return item("historyHome")->isVisible() && !prompt->property("visible").toBool() &&
                player.videoPolicy() == "history" && player.audioPolicy() == "never" &&
                QSettings().value("videoCompletion") == "history";
        })) return false;
        player.setVideoPolicy("always");
        player.open(originalFile);
        if (!until("play before automatic handoff", [&] { return player.loaded && player.episode == 0; })) return false;
        if (!finish() || !until("always policy advances without a prompt", [&] {
            return player.episode == 1 && !player.paused && player.position > .1 && player.nextFile.isEmpty();
        })) return false;
        player.setVideoPolicy("never");
        player.openEpisode(0);
        if (!until("play before never policy", [&] { return player.loaded && player.episode == 0; })) return false;
        if (!finish() || !until("never policy holds the completed file", [&] {
            return player.paused && player.position == player.duration && player.episode == 0 && player.nextFile.isEmpty();
        })) return false;
        auto *segments = qobject_cast<Segments *>(qmlContext(&root)->contextProperty("segments").value<QObject *>());
        if (!segments) return false;
        {
            // Drifting subtitles are offered a fix found in the background, like Skip Intro.
            auto *subtitles = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
            auto *fix = item("fixSubtitles");
            auto *dismiss = item("dismissSubtitleFix");
            if (!subtitles || !fix || !dismiss) return false;
            const auto drift = QFileInfo(originalFile).dir().filePath("Sync/Drift.mkv");
            player.open(drift);
            if (!until("drifting subtitles offer a fix without opening sync", [&] {
                return player.loaded && subtitles->property("fixState").toInt() == 1 && fix->isVisible() && dismiss->isVisible()
                    && fix->property("text") == "Fix Subtitles" && subtitles->fixSummary().contains("drift")
                    && player.timing().rate == 1 && !subtitles->detecting();
            })) return false;
            if (!output.isEmpty()) capture().save(output + ".fix-subtitles.png");
            click(fix, .5);
            if (!until("Fix Subtitles applies the detected drift and offers Undo", [&] {
                const auto t = player.timing();
                return t.rate > .972 && t.rate < .977 && std::abs(t.videoTime(100, 100) - 96.5) < .4
                    && subtitles->property("fixState").toInt() == 2 && fix->property("text") == "Undo Fix" && !dismiss->isVisible();
            })) return false;
            click(fix, .5);
            if (!until("Undo Fix restores the original timing and hides the offer", [&] {
                const auto t = player.timing();
                return t.rate == 1 && t.offset == 0 && t.shifts.isEmpty() && subtitles->property("fixState").toInt() == 0 && !fix->isVisible();
            })) return false;
            player.open(QFileInfo(originalFile).dir().filePath("Episode 2.mkv"));
            if (!until("another file clears the drift video", [&] { return player.loaded && !player.mediaPath().contains("Drift"); })) return false;
            player.open(drift);
            QElapsedTimer quiet;
            quiet.start();
            if (!until("an undone fix isn't offered again for that video", [&] {
                // A dismissed video isn't even read again.
                return player.loaded && player.mediaPath() == drift && quiet.elapsed() > 2500
                    && subtitles->property("fixState").toInt() == 0 && !subtitles->hasCues();
            })) return false;
            subtitles->setAutoFix(true);
            player.open(QFileInfo(originalFile).dir().filePath("Sync/Drift again.mkv"));
            if (!until("automatic fixes apply on their own and still offer Undo", [&] {
                const auto t = player.timing();
                return player.loaded && t.rate > .972 && t.rate < .977 && subtitles->property("fixState").toInt() == 2 && fix->isVisible();
            })) return false;
            subtitles->setAutoFix(false);
        }
        const auto intro = QFileInfo(originalFile).dir().filePath("Season 2/Intro.mkv");
        player.open(intro);
        if (!until("chapters named Intro and Outro mark nothing to skip", [&] {
            return player.loaded && player.position > .3 && player.navigation.chapterList().size() == 3 &&
                segments->ranges().isEmpty() && !item("skipSegment")->isVisible();
        })) return false;
        const QList<EpisodeAudio::Segment> detected{{{0, 10}, EpisodeAudio::Kind::Intro},
                                                    {{20, player.duration}, EpisodeAudio::Kind::Outro}};
        segments->assume(intro, detected);
        if (!until("a detected opening offers a skip button", [&] {
            auto *skip = item("skipSegment");
            return player.loaded && !player.paused && segments->active() == 1 && skip->isVisible()
                && skip->property("text") == "Skip Intro" && skip->height() == 32
                && skip->x() + skip->width() == root.width() - 24 && skip->y() + skip->height() == rail->y() - 24;
        })) return false;
        auto *track = item("progressTrack");
        if (!track) return false;
        // Sample an interior dash, the next cutout and the background below it.
        const auto checkTrack = [&](bool dismissed, bool played) {
            const auto im = capture();
            const auto at = [&](double x, double dy = 0.) {
                const auto p = track->mapToScene({x, track->height()/2 + dy});
                return im.pixelColor(int(p.x()), int(p.y())).rgb();
            };
            const auto background = rail->property("color").value<QColor>().rgb();
            const auto accent = root.property("accent").value<QColor>().rgb();
            const double outro = 20 * track->width() / player.duration;
            const auto unplayed = at(track->width() * .5);
            return unplayed != background && unplayed != accent
                && at(34) == (played ? accent : unplayed)
                && at(38.5) == (dismissed ? unplayed : background)
                && at(36, track->height()/2 + 3) == background
                && at(outro + 10) == unplayed && at(outro + 14.5) == background;
        };
        if (!until("intro and outro cut gaps into the unplayed track", [&] {
            return segments->ranges().size() == 2 && checkTrack(false, false);
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".skip.png");
        {
            // Press the button and release away from it, so it takes no action.
            auto *skip = item("skipSegment");
            const auto on = skip->mapToScene({skip->width() / 2, skip->height() / 2});
            const auto away = video->mapToScene({video->width() / 2, video->height() / 2});
            mouse(on, QEvent::MouseButtonPress, Qt::LeftButton);
            mouse(away, QEvent::MouseMove, Qt::LeftButton);
            mouse(away, QEvent::MouseButtonRelease, Qt::NoButton);
            const bool paused = player.paused;
            if (skip->hasActiveFocus() || !keyPress(Qt::Key_Space) ||
                !until("pressing Skip Intro with the mouse leaves the keys with the player", [&] { return player.paused != paused; }))
                return false;
            player.togglePause();
            if (!until("playing again after the skip button press", [&] { return player.paused == paused; })) return false;
            // Reached with Tab, the button keeps focus until it hides, then the keys go back to the player.
            const double before = player.position;
            skip->forceActiveFocus(Qt::TabFocusReason);
            player.seek(12);
            if (!until("the skip button hides once the intro is past", [&] { return !skip->isVisible() && player.position > 11.9; })) return false;
            const bool running = player.paused;
            if (skip->hasActiveFocus() || !keyPress(Qt::Key_Space) ||
                !until("Space reaches the player after a focused skip button hides", [&] { return player.paused != running; })) {
                qCritical("FAIL a hidden skip button keeps the keys");
                return false;
            }
            player.togglePause();
            player.seek(before);
            if (!until("back before the intro ends", [&] { return std::abs(player.position - before) < .3 && skip->isVisible() && player.paused == running; }))
                return false;
            // The same when the intro ends while another window has the keyboard.
            skip->forceActiveFocus(Qt::TabFocusReason);
            QFocusEvent focusOut(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
            QCoreApplication::sendEvent(&window, &focusOut);
            player.seek(12);
            if (!until("the skip button hides while the window is in the background", [&] { return !skip->isVisible() && player.position > 11.9; }))
                return false;
            QFocusEvent focusBack(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
            QCoreApplication::sendEvent(&window, &focusBack);
            const bool resumed = player.paused;
            if (skip->hasActiveFocus() || !keyPress(Qt::Key_Space) ||
                !until("Space reaches the player after the skip button hid in the background", [&] { return player.paused != resumed; })) {
                qCritical("FAIL a skip button that hid in the background keeps the keys");
                return false;
            }
            player.togglePause();
            player.seek(before);
            if (!until("back before the intro ends again", [&] { return std::abs(player.position - before) < .3 && skip->isVisible() && player.paused == running; }))
                return false;
        }
        if (!until("short intro cuts stay within the detected interval at every rail width", [&] {
            constexpr double start = 413.375, end = 443.25, duration = 2658.963;
            const QVariantList ranges{QVariantMap{{"start", start}, {"end", end}}};
            for (int width : {160, 360, 650, 1200, 2400}) {
                QVariant result;
                if (!QMetaObject::invokeMethod(track, "piecesFor", Q_RETURN_ARG(QVariant, result),
                        Q_ARG(QVariant, ranges), Q_ARG(QVariant, duration), Q_ARG(QVariant, width))) return false;
                if (result.userType() == qMetaTypeId<QJSValue>()) result = result.value<QJSValue>().toVariant();
                const auto pieces = result.toList();
                if (pieces.size() < 3) return false;
                for (int i = 1; i < pieces.size(); ++i) {
                    const auto previous = pieces[i - 1].toMap();
                    const double left = previous["x"].toDouble() + previous["width"].toDouble();
                    const double right = pieces[i].toMap()["x"].toDouble();
                    if (right <= left || right - left > 4.001 ||
                        left * duration / width < start - .001 || right * duration / width > end + .001) return false;
                }
            }
            return true;
        })) return false;
        segments->toggle(1);
        if (!until("dismissing intro restores only that stretch of track", [&] {
            return segments->ranges().size() == 1 && !item("skipSegment")->isVisible() && checkTrack(true, false);
        })) return false;
        segments->toggle(1);
        segments->setProperty("autoIntro", true);
        // seekTo publishes its target immediately. Wait for decoded playback to
        // advance beyond the cut before sending a second, reverse seek.
        if (!until("automatic intro skip lands in the main chapter", [&] {
            return player.position > 10.15 && player.position < 12 && !player.paused && segments->active() == 0;
        })) return false;
        if (!until("played intro keeps its gaps and uses the progress color", [&] {
            return checkTrack(false, true);
        })) return false;
        if (!output.isEmpty()) capture().save(output + ".segments.png");
        player.seek(1.);
        if (!until("seeking back allows watching the intro", [&] {
            return player.position > 1.15 && player.position < 2 && segments->active() == 1;
        })) return false;
#include "SegmentChecks.inc"
        player.seek(21.);
        if (!until("closing segment offers Skip Outro", [&] {
            return segments->active() == 2 && item("skipSegment")->property("text") == "Skip Outro";
        })) return false;
#include "ABLoopEndChecks.inc"
        // Use a separate track on the final fixture so other tests retain
        // their original subtitle menus and remembered preferences.
        QTemporaryDir directory;
        if (!directory.isValid()) return false;
        QFile styled(directory.filePath("source.ass"));
        if (!styled.open(QIODevice::WriteOnly)) return false;
        styled.write("[Script Info]\nScriptType: v4.00+\n[Events]\n"
                     "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
                     "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,{\\i1\\k10\\fad(100,200)}Styled, text{\\i0}\n"
                     "Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,{\\move(5,6,7,8,20,40)}Literal \\k10\n");
        styled.close();
        auto *sync = qobject_cast<SubtitleSync *>(qmlContext(&root)->contextProperty("subtitleSync").value<QObject *>());
        if (!sync || !addsSubtitles(player, styled.fileName())) return false;
        sync->setActive(true);
        player.togglePause();
        player.seek(1.5);
        player.chooseAspect(3);
        if (!until("styled ASS cue visible at 16:10", [&] {
            return player.paused && pictureFits(1.6) && whitePixels() > 70;
        })) return false;
        const int styledPixels = whitePixels();
        player.chooseAspect(6);
        if (!until("1:1 keeps ASS lettering unstretched", [&] {
            return pictureFits(1) && std::abs(whitePixels() - styledPixels) < styledPixels / 10;
        })) return false;
        player.chooseAspect(0);
        player.seek(2);
        if (!until("ASS source enables style-preserving export", [&] {
            return player.paused && std::abs(player.position - 2.) < .005 && sync->rows().size() == 2 && sync->styled();
        })) return false;
        sync->select(0);
        sync->match(false);
        player.seek(5);
        if (!until("ASS second point ready", [&] { return std::abs(player.position - 5.) < .005; })) return false;
        sync->select(1);
        sync->match(true);
        QFile adjusted(directory.filePath("synced.ass"));
        bool replaced = true, saved = false;
        sync->exportTo(styled.fileName(), true, [&replaced](bool done) { replaced = done; });
        sync->exportTo(adjusted.fileName(), true, [&saved](bool done) { saved = done; });
        if (replaced || !saved || !adjusted.open(QIODevice::ReadOnly)) return false;
        const auto data = adjusted.readAll();
        if (!until("standalone ASS scales effect times and preserves coordinates, tags and plain dialogue", [&] {
            return data.contains("0:00:02.00,0:00:03.50") && data.contains("{\\i1\\k15\\fad(150,300)}Styled, text{\\i0}")
                && data.contains("{\\move(5,6,7,8,30,60)}Literal \\k10");
        })) return false;
        {
            // A clip of an ASS track keeps its styles in an ASS sidecar, retimed like the sync export.
            auto &clips = *qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            player.seek(6);
            if (!until("seek to the end of a styled clip", [&] { return std::abs(player.position - 6.) < .005; })) return false;
            clips.quickExport("last3", ClipFormat::Audio, directory.filePath("Clips"));
            if (!until("styled clip export finished", [&] { return !clips.running() && !clips.property("output").toString().isEmpty(); })) {
                qCritical() << clips.property("error");
                return false;
            }
            const QDir clip(clips.property("output").toString());
            QFile script(clip.filePath(clip.dirName() + ".ass"));
            const auto text = script.open(QFile::ReadOnly) ? script.readAll() : QByteArray();
            // FFmpeg writes this unstyled fixture's layer as Marked=0.
            if (!text.startsWith("[Script Info]\nScriptType: v4.00+") ||
                !text.contains(",0:00:00.00,0:00:00.50,Default,,0,0,0,,{\\i1\\k15\\fad(150,300)}Styled, text{\\i0}\n") ||
                !text.contains(",0:00:02.00,0:00:03.00,Default,,0,0,0,,{\\move(5,6,7,8,30,60)}Literal \\k10\n") ||
                !clip.entryList({"*.srt"}, QDir::Files).isEmpty()) {
                qCritical() << "FAIL styled clip keeps ASS" << text << clip.entryList();
                return false;
            }
            qInfo("PASS styled clip keeps ASS");
            clips.dismiss();
        }
        sync->setActive(false);
        {
            // Equal-length cues turn into identical rectangles if fallback fails.
            // 国 has many more bright pixels than the single stroke in 一.
            const QDir cjk(QFileInfo(originalFile).dir().filePath("CJK"));
            qualityPrefs->resetSubtitleAppearance();
            player.open(cjk.filePath("Embedded.mkv"));
            if (!until("embedded Chinese subtitles loaded", [&] {
                return player.loaded && player.title == "Embedded.mkv" && player.subtitleTracks.size() == 1;
            })) return false;
            if (!player.paused) player.togglePause();
            player.chooseTrack(false, player.subtitleTracks.first().toMap()["trackId"].toInt());
            const auto differentGlyphs = [&](const char *name) {
                // A seek publishes its target before the renderer replaces the
                // last frame. Clear the previous cue before measuring this track.
                player.seek(7.);
                if (!until("past the Chinese captions", [&] {
                    return player.paused && player.position > 6 && whitePixels() < 10;
                })) return false;
                player.seek(1.);
                if (!until("Chinese caption on screen", [&] {
                    return player.paused && player.position < 3 && whitePixels() > 100;
                })) return false;
                const int dense = whitePixels();
                player.seek(4.);
                return until(name, [&] {
                    const int sparse = whitePixels();
                    return player.position > 3 && sparse > 10 && sparse * 2 < dense;
                });
            };
            if (!differentGlyphs("embedded Chinese glyphs with default font")) return false;
            qualityPrefs->setProperty("subtitleFont", "Courier New");
            if (!addsSubtitles(player, cjk.filePath("Chinese.srt")) ||
                !differentGlyphs("external Chinese SRT with a Latin font")) return false;
            qualityPrefs->resetSubtitleAppearance();
        }
        {
            // A busy window hears late where playback stopped. A clip marked there still starts at that time.
            auto &clips = *qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            for (int i = 0; i < 4; ++i) {
                player.seek(3);
                player.togglePause();
                if (!until("playback runs before a clip mark", [&] { return !player.paused && player.position > 3.2; })) return false;
                QThread::msleep(60);
                player.togglePause();
                clips.markStart();
                if (!stopped("playback stops at a clip mark")) return false;
                // Opening the editor shows the marks.
                clips.toggle();
                const double start = clips.start();
                clips.toggle();
                if (std::abs(start - player.position) > .001) {
                    qWarning("FAIL a clip marked right after a pause starts where playback stopped: %.3f, not %.3f", start, player.position);
                    return false;
                }
            }
            qInfo("PASS a clip marked right after a pause starts where playback stopped");
        }
        {
            // The clip has a picture only if the export starts reading before the keyframe it needs.
            const QDir broadcast(QFileInfo(originalFile).dir().filePath("Broadcast"));
            auto &clips = *qobject_cast<ClipExport *>(qmlContext(&root)->contextProperty("clips").value<QObject *>());
            player.open(broadcast.filePath("Recording.ts"));
            if (!until("recording loaded", [&] { return player.loaded && player.hasVideo && player.title == "Recording.ts"; })) return false;
            if (!player.paused) player.togglePause();
            player.seek(22.);
            if (!until("recording between keyframes", [&] { return std::abs(player.position - 22.) < .1; })) return false;
            clips.quickExport("last2", ClipFormat::Joined, broadcast.path());
            clips.cancel();
            if (!until("cancelling while the export looks for a keyframe leaves nothing", [&] {
                return !clips.running() && clips.property("error").toString() == "Export cancelled." &&
                       broadcast.entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot) == QStringList{"Recording.ts"};
            })) return false;
            clips.dismiss();
            clips.quickExport("last2", ClipFormat::Joined, broadcast.path());
            if (!until("clip from a recording exported", [&] { return !clips.running(); })) return false;
            const QDir clip(clips.property("output").toString());
            player.open(clip.filePath(clip.dirName() + ".mp4"));
            if (!until("clip from a recording has its picture", [&] {
                return player.loaded && player.hasVideo && std::abs(player.duration - 2) < .15;
            })) return false;
            clips.dismiss();
            const QDir lossless(QFileInfo(originalFile).dir().filePath("Lossless"));
            player.open(lossless.filePath("Mono.mkv"));
            if (!until("sound after silence loaded", [&] { return player.loaded && player.hasVideo && player.title == "Mono.mkv"; })) return false;
            if (!player.paused) player.togglePause();
            player.seek(6.);
            if (!until("sound after silence reached", [&] { return std::abs(player.position - 6.) < .1; })) return false;
            clips.quickExport("last2", ClipFormat::Joined, lossless.path());
            if (!until("clip with sound after silence exported", [&] {
                return !clips.running() && !clips.property("output").toString().isEmpty();
            })) {
                qCritical() << clips.property("error");
                return false;
            }
            clips.dismiss();
        }
#include "AudioSyncChecks.inc"
#include "CrossfadeChecks.inc"
#include "SleepTimerChecks.inc"
#include "SparsePictureChecks.inc"
#include "OutputChecks.inc"
#include "UndecodableChecks.inc"
#include "LoudnessChecks.inc"
#include "MediaArtworkChecks.inc"
#include "TrackSwitchChecks.inc"
#include "EarlyEndChecks.inc"
#include "OutroEndChecks.inc"
#include "JumpEndChecks.inc"
        return true;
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
