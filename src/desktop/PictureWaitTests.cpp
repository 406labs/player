// Asks mpv while it opens a video and jumps in it, as Player's window does, with nobody else to draw its pictures.
#include "MpvCalls.h"
#include <QByteArray>
#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <atomic>
#include <clocale>
#include <cstring>
#include <deque>
#include <future>
#include <memory>
#include <mpv/render.h>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << "Failure at" << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
constexpr int side = 16, rate = 10, pictures = 100;
// Each picture has a gray of its own.
constexpr int gray(int picture) { return 20 + 2 * picture; }

class Video {
public:
    explicit Video(const QByteArray &path) : path(path) {
        for (const auto &[name, value] : std::initializer_list<std::pair<const char *, QByteArray>>{{"vo", "libmpv"}, {"ao", "null"}, {"config", "no"},
                {"load-scripts", "no"}, {"ytdl", "no"}, {"hwdec", "no"}, {"keep-open", "yes"}, {"osd-level", "0"}, {"demuxer", "rawvideo"}, {"demuxer-rawvideo-mp-format", "rgb24"},
                {"demuxer-rawvideo-w", QByteArray::number(side)}, {"demuxer-rawvideo-h", QByteArray::number(side)}, {"demuxer-rawvideo-fps", QByteArray::number(rate)}})
            if (mpv_set_option_string(mpv.get(), name, value.constData()) < 0) qFatal("mpv has no option %s", name);
        mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_SW)}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        if (mpv_initialize(mpv.get()) < 0 || mpv_request_log_messages(mpv.get(), "v") < 0 || mpv_render_context_create(&context, mpv.get(), params) < 0)
            qFatal("Can't start mpv");
        mpv_render_context_set_update_callback(context, [](void *) { PictureWait::ready(); }, nullptr);
    }
    ~Video() { mpv_render_context_free(context); }

    // Opens the video paused at a time, or jumps there, and asks mpv until the picture is there.
    bool goes(double time, bool opens) {
        const auto place = QByteArray::number(time), start = "pause=yes,start=" + place;
        const char *load[] = {"loadfile", path.constData(), "replace", "-1", start.constData(), nullptr};
        const char *seek[] = {"seek", place.constData(), "absolute+exact", nullptr};
        // mpv is done with these before it has the picture.
        if (mpvCommand(mpv.get(), opens ? load : seek) < 0) return false;
        QElapsedTimer clock;
        clock.start();
        for (bool there = false; !there && clock.elapsed() < 30000;) {
            double at = 0;
            mpvGet(mpv.get(), "time-pos", MPV_FORMAT_DOUBLE, &at);
            // mpv hands out its messages after everything else.
            for (const mpv_event *event; (event = mpv_wait_event(mpv.get(), 0))->event_id != MPV_EVENT_NONE;) {
                if (event->event_id == MPV_EVENT_LOG_MESSAGE && strstr(static_cast<mpv_event_log_message *>(event->data)->text, "not being called or stuck")) ++gaveUp;
                there = there || event->event_id == MPV_EVENT_PLAYBACK_RESTART;
            }
            if (there) return true;
        }
        return false;
    }
    void take() {
        if (!(mpv_render_context_update(context) & MPV_RENDER_UPDATE_FRAME)) return;
        int skip = 1, block = 0;
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SKIP_RENDERING, &skip}, {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        mpv_render_context_render(context, params);
        ++taken;
    }
    // The gray of the picture that a window would show now.
    int draw() {
        mpv_render_context_update(context);
        int size[] = {side, side}, block = 0;
        size_t stride = side * 3;
        QByteArray pixels(side * side * 3, 0);
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SW_SIZE, size}, {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("rgb24")}, {MPV_RENDER_PARAM_SW_STRIDE, &stride},
            {MPV_RENDER_PARAM_SW_POINTER, pixels.data()}, {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        return mpv_render_context_render(context, params) < 0 ? -1 : uchar(pixels[pixels.size() / 2]);
    }
    int gaveUp = 0;
    std::atomic<int> taken = 0;

private:
    const QByteArray path;
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> mpv{mpv_create(), mpv_terminate_destroy};
    mpv_render_context *context = nullptr;
};

// Draws in a thread of its own, as Qt does on some systems.
class Painter {
public:
    ~Painter() {
        post({});
        thread.join();
    }
    void post(std::function<void()> job) {
        const std::lock_guard locked(lock);
        jobs.push_back(std::move(job));
        changed.notify_all();
    }

private:
    void work() {
        for (;;) {
            std::unique_lock locked(lock);
            changed.wait(locked, [this] { return !jobs.empty(); });
            const auto job = std::move(jobs.front());
            jobs.pop_front();
            locked.unlock();
            if (!job) return;
            job();
        }
    }
    std::mutex lock;
    std::condition_variable changed;
    std::deque<std::function<void()>> jobs;
    std::thread thread{[this] { work(); }};
};

// Opens and jumps. Returns how often mpv gave up on a picture, or -1.
int gaveUp(Video &video, Painter *painter = nullptr) {
    video.gaveUp = video.taken = 0;
    for (const auto &[time, opens] : {std::pair(3., true), {6., false}, {1.5, false}, {8., true}, {4.2, true}}) {
        if (!video.goes(time, opens)) return -1;
        // A paused video has only this picture. It may not get lost, whether it was taken or not.
        std::packaged_task<int()> draw([&] { return video.draw(); });
        if (painter) painter->post([&] { draw(); });
        else draw();
        const int shown = draw.get_future().get(), expected = gray(qRound(time * rate));
        if (std::abs(shown - expected) <= 1) continue;
        qCritical() << "Another picture at" << time << shown << "instead of" << expected;
        return -1;
    }
    return video.gaveUp;
}

int testVideo(Video &video) {
    // Nobody draws, as in a hidden window. mpv gives up on its pictures after 200 ms each, and then answers.
    PictureWait::setTake([] {});
    CHECK(gaveUp(video) > 0, << "The other checks prove nothing");
    // In this thread.
    PictureWait::setTake([&] { video.take(); });
    CHECK(gaveUp(video) == 0, << video.gaveUp);
    CHECK(video.taken > 0);
    {
        Painter painter;
        PictureWait::setTake([&] { painter.post([&] { video.take(); }); });
        CHECK(gaveUp(video, &painter) == 0, << video.gaveUp);
        CHECK(video.taken > 0);
        PictureWait::setTake({});
    }
    return 0;
}

int testWait() {
    using namespace std::chrono_literals;
    const auto window = std::this_thread::get_id();
    std::atomic<int> taken = 0;
    std::atomic<bool> right = true;
    PictureWait::setTake([&] {
        // A call from here can't wait for another picture.
        right = right && std::this_thread::get_id() == window && PictureWait::during([] { return std::this_thread::get_id(); }) == window;
        ++taken;
    });
    int handled = 0;
    QMetaObject::invokeMethod(QCoreApplication::instance(), [&] { ++handled; }, Qt::QueuedConnection);
    // One picture was ready before the call, and one comes during it.
    PictureWait::ready();
    CHECK(PictureWait::during([&] {
        const QDeadlineTimer limit(10000);
        for (int count : {1, 2}) {
            while (taken < count && !limit.hasExpired()) std::this_thread::sleep_for(1ms);
            if (count == 1) PictureWait::ready();
        }
        return std::this_thread::get_id();
    }) != window);
    CHECK(taken == 2 && right, << taken);
    CHECK(!handled, << "The window handled an event while it waited");
    QCoreApplication::processEvents();
    CHECK(handled == 1);
    // Another thread waits by itself.
    std::thread other([&] {
        const auto own = std::this_thread::get_id();
        right = right && PictureWait::during([&] { return std::this_thread::get_id() == own; });
    });
    other.join();
    CHECK(right && taken == 2);
    // Without a video there's nothing to take.
    PictureWait::setTake({});
    CHECK(PictureWait::during([] { return std::this_thread::get_id(); }) == window);
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    setlocale(LC_NUMERIC, "C");
    QTemporaryDir folder;
    QFile file(folder.filePath("Video.rgb"));
    CHECK(file.open(QFile::WriteOnly));
    for (int picture = 0; picture < pictures; ++picture) file.write(QByteArray(side * side * 3, char(gray(picture))));
    file.close();
    Video video(file.fileName().toUtf8());
    const int failed = testVideo(video);
    return testWait() || failed;
}
