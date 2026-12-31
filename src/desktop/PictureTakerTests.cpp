// Asks mpv while it opens a video and jumps in it, as Player's window does, and draws only afterwards.
#include "PictureTaker.h"
#include <QByteArray>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <clocale>
#include <cstring>
#include <memory>
#include <mpv/client.h>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << "Failure at" << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
constexpr int side = 16, rate = 10, pictures = 100;
// Each picture has a gray of its own.
constexpr int gray(int picture) { return 20 + 2 * picture; }

class Video {
public:
    Video(QByteArray path, bool takes) : path(std::move(path)) {
        // Only options that every mpv has. The AppImage's is built without scripts.
        for (const auto &[name, value] : std::initializer_list<std::pair<const char *, QByteArray>>{{"vo", "libmpv"}, {"ao", "null"}, {"config", "no"},
                {"hwdec", "no"}, {"keep-open", "yes"}, {"osd-level", "0"}, {"video-timing-offset", "0"}, {"demuxer", "rawvideo"},
                {"demuxer-rawvideo-mp-format", "rgb24"}, {"demuxer-rawvideo-w", QByteArray::number(side)},
                {"demuxer-rawvideo-h", QByteArray::number(side)}, {"demuxer-rawvideo-fps", QByteArray::number(rate)}})
            if (mpv_set_option_string(mpv.get(), name, value.constData()) < 0) qFatal("mpv has no option %s", name);
        mpv_render_param params[] = {{MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_SW)}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        if (mpv_initialize(mpv.get()) < 0 || mpv_request_log_messages(mpv.get(), "v") < 0 || mpv_render_context_create(&context, mpv.get(), params) < 0)
            qFatal("Can't start mpv");
        if (takes) taker = std::make_unique<PictureTaker>(context, [this] { ++ready; });
    }
    ~Video() {
        taker.reset();
        const int before = ready;
        mpv_render_context_free(context);
        if (ready != before) qFatal("A picture was taken after the end");
    }
    bool open(double time, bool paused = true) {
        const auto options = QByteArray(paused ? "pause=yes" : "pause=no") + ",start=" + QByteArray::number(time);
        const char *load[] = {"loadfile", path.constData(), "replace", "-1", options.constData(), nullptr};
        return mpv_command(mpv.get(), load) >= 0;
    }
    bool jump(double time) {
        const auto place = QByteArray::number(time);
        const char *seek[] = {"seek", place.constData(), "absolute+exact", nullptr};
        return mpv_command(mpv.get(), seek) >= 0;
    }
    // Asks mpv until the first picture is there.
    bool shows() {
        QElapsedTimer clock;
        clock.start();
        for (bool there = false; !there && clock.elapsed() < 30000;) {
            position();
            // mpv hands out its messages after everything else.
            for (const mpv_event *event; (event = mpv_wait_event(mpv.get(), 0))->event_id != MPV_EVENT_NONE;) {
                if (event->event_id == MPV_EVENT_LOG_MESSAGE && strstr(static_cast<mpv_event_log_message *>(event->data)->text, "not being called or stuck")) ++gaveUp;
                there = there || event->event_id == MPV_EVENT_PLAYBACK_RESTART;
            }
            if (there) return true;
        }
        return false;
    }
    double position() {
        double at = 0;
        mpv_get_property(mpv.get(), "time-pos", MPV_FORMAT_DOUBLE, &at);
        return at;
    }
    // The gray of the picture that the window shows now, at any size.
    int draw(int width = side, int height = side) {
        std::unique_lock<std::mutex> alone;
        if (taker) alone = taker->drawing();
        mpv_render_context_update(context);
        if (taker && taker->took()) ++fresh;
        int size[] = {width, height}, block = 0;
        size_t stride = width * 3;
        QByteArray pixels(stride * height, 0);
        mpv_render_param params[] = {{MPV_RENDER_PARAM_SW_SIZE, size}, {MPV_RENDER_PARAM_SW_FORMAT, const_cast<char *>("rgb24")}, {MPV_RENDER_PARAM_SW_STRIDE, &stride},
            {MPV_RENDER_PARAM_SW_POINTER, pixels.data()}, {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
        return mpv_render_context_render(context, params) < 0 ? -1 : uchar(pixels[height / 2 * stride + width / 2 * 3]);
    }
    // How often mpv waited in vain, how many new pictures were drawn, and how often there was something to draw.
    int gaveUp = 0, fresh = 0;
    std::atomic<int> ready = 0;

private:
    const QByteArray path;
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> mpv{mpv_create(), mpv_terminate_destroy};
    mpv_render_context *context = nullptr;
    std::unique_ptr<PictureTaker> taker;
};

// Opens and jumps. Returns how often mpv gave up on a picture, or -1.
int gaveUp(Video &video) {
    for (const auto &[time, opens] : {std::pair(3., true), {6., false}, {1.5, false}, {8., true}, {4.2, true}}) {
        if (!(opens ? video.open(time) : video.jump(time)) || !video.shows()) return -1;
        // A paused video has only this picture. It may not get lost.
        const int shown = video.draw(), expected = gray(qRound(time * rate));
        if (std::abs(shown - expected) <= 1) continue;
        qCritical() << "Another picture at" << time << shown << "instead of" << expected;
        return -1;
    }
    return video.gaveUp;
}

int testOpening(const QByteArray &path) {
    {
        Video video(path, false);
        CHECK(PictureTaker::running == 0);
        CHECK(gaveUp(video) > 0, << "The other checks prove nothing");
    }
    Video video(path, true);
    CHECK(PictureTaker::running == 1);
    CHECK(gaveUp(video) == 0, << video.gaveUp);
    CHECK(video.ready > 0 && video.fresh == 5, << video.ready << video.fresh);
    // Many at once, of which only the last one stays.
    for (int time = 1; time < 9; ++time) CHECK(video.open(time));
    QElapsedTimer clock;
    clock.start();
    int shown = 0;
    while (std::abs((shown = video.draw()) - gray(8 * rate)) > 1) {
        CHECK(clock.elapsed() < 30000, << shown);
        CHECK(video.shows() || clock.elapsed() < 30000);
    }
    CHECK(video.gaveUp == 0, << video.gaveUp);
    return 0;
}

// The window changes its size while the video plays.
int testSizes(const QByteArray &path) {
    Video video(path, true);
    CHECK(video.open(0, false) && video.shows());
    QElapsedTimer clock;
    clock.start();
    for (int size = 0, last = 0; clock.elapsed() < 1500; ++size) {
        // Below 8 pixels, scaling changes the gray itself.
        const int shown = video.draw(8 + size % 53, 8 + size % 31);
        CHECK(shown >= gray(0) && shown <= gray(pictures) && shown >= last, << shown << last);
        last = shown;
        video.position();
    }
    CHECK(video.fresh >= 5, << video.fresh);
    return 0;
}

// The window closes at any moment, also while a picture is being taken.
int testClosing(const QByteArray &path) {
    for (int time = 0; time < 60; ++time) {
        Video video(path, true);
        CHECK(video.open(time % 8, time % 2));
        // From before the first picture until after it.
        std::this_thread::sleep_for(std::chrono::microseconds(500 * time));
    }
    CHECK(PictureTaker::running == 0);
    return 0;
}
}

int main() {
    setlocale(LC_NUMERIC, "C");
    QTemporaryDir folder;
    QFile file(folder.filePath("Video.rgb"));
    CHECK(file.open(QFile::WriteOnly));
    for (int picture = 0; picture < pictures; ++picture) file.write(QByteArray(side * side * 3, char(gray(picture))));
    file.close();
    const auto path = file.fileName().toUtf8();
    return testOpening(path) || testSizes(path) || testClosing(path);
}
