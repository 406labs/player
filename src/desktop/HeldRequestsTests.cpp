// Holds mpv while it's sent several requests, and checks that it always goes on afterwards.
#include "HeldRequests.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <clocale>
#include <functional>
#include <memory>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << "Failure at" << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
constexpr uint64_t holding = 1, dropping = 2, jumping = 3, stalling = 4;

class Mpv {
public:
    Mpv() {
        // Only options that every mpv has. The AppImage's is built without scripts.
        for (const auto &[name, value] : {std::pair{"vo", "null"}, {"ao", "null"}, {"config", "no"}, {"keep-open", "yes"}, {"input-default-bindings", "no"}})
            if (mpv_set_option_string(handle.get(), name, value) < 0) qFatal("mpv has no option %s", name);
        if (mpv_initialize(handle.get()) < 0) qFatal("Can't start mpv");
        requests = std::make_unique<HeldRequests>(handle.get());
    }
    int load(const QByteArray &path, uint64_t reply = 0) const {
        const char *args[] = {"loadfile", path.constData(), nullptr};
        return mpv_command_async(handle.get(), reply, args);
    }
    int drop() const {
        const char *args[] = {"drop-buffers", nullptr};
        return mpv_command_async(handle.get(), dropping, args);
    }
    // Keeps mpv from taking requests for a while.
    int stall() const {
        mpv_stream_cb_add_ro(handle.get(), "late", nullptr, [](void *, char *, mpv_stream_cb_info *file) -> int {
            QThread::msleep(200);
            file->read_fn = [](void *, char *, std::uint64_t) -> std::int64_t { return 0; };
            file->close_fn = [](void *) {};
            return 0;
        });
        const char *args[] = {"load-input-conf", "late://", nullptr};
        return mpv_command_async(handle.get(), stalling, args);
    }
    int jump(double seconds) const { return mpv_set_property_async(handle.get(), jumping, "time-pos", MPV_FORMAT_DOUBLE, &seconds); }
    // The answers that come within this time, in their order. A failed one is negative.
    QList<int> answers(int count, int milliseconds) const {
        QList<int> all;
        QElapsedTimer clock;
        for (clock.start(); all.size() < count && clock.elapsed() < milliseconds;) {
            const auto *event = mpv_wait_event(handle.get(), .01);
            if (event->event_id == MPV_EVENT_COMMAND_REPLY || event->event_id == MPV_EVENT_SET_PROPERTY_REPLY)
                all << (event->error < 0 ? -1 : 1) * int(event->reply_userdata);
        }
        return all;
    }
    // Once an event was lost because its queue was full, mpv accepts nothing until everything has been read.
    void readRest() const {
        while (mpv_wait_event(handle.get(), 0)->event_id != MPV_EVENT_NONE) {}
    }
    bool reaches(mpv_event_id wanted) const {
        return waitUntil([&] {
            for (;;) {
                const auto event = mpv_wait_event(handle.get(), 0)->event_id;
                if (event == wanted) return true;
                if (event == MPV_EVENT_NONE) return false;
            }
        }, {});
    }
    // Asks mpv and waits for the answer, which never comes while it's held.
    bool goesOn() const {
        char *value = mpv_get_property_string(handle.get(), "volume");
        const bool answered = value;
        mpv_free(value);
        return answered;
    }

    std::unique_ptr<HeldRequests> requests;
    std::unique_ptr<mpv_handle, decltype(&mpv_terminate_destroy)> handle{mpv_create(), mpv_terminate_destroy};
};

int run(const QByteArray &video) {
    constexpr int limit = patience * 1000;
    {
        Mpv mpv, other;
        CHECK(mpv.load(video) >= 0 && mpv.reaches(MPV_EVENT_PLAYBACK_RESTART));
        for (int round = 0; round < 5; ++round) {
            {
                const auto held = mpv.requests->hold(holding);
                CHECK(mpv.drop() >= 0);
                const auto early = mpv.answers(1, 100);
                CHECK(early.isEmpty(), << "mpv takes the first request before the second one is sent" << early);
                CHECK(mpv.jump(20 + round) >= 0);
                // A crossfade has a second mpv, which goes on.
                CHECK(other.goesOn());
            }
            const auto all = mpv.answers(3, limit);
            CHECK(all == QList<int>({holding, dropping, jumping}), << all);
            CHECK(mpv.reaches(MPV_EVENT_PLAYBACK_RESTART));
        }
        qInfo("PASS mpv takes requests as one, and in their order");

        // Without the second request, as when it can't be sent.
        { const auto held = mpv.requests->hold(holding); CHECK(mpv.drop() >= 0); }
        CHECK(mpv.answers(2, limit) == QList<int>({holding, dropping}) && mpv.goesOn());
        // Without any.
        { const auto held = mpv.requests->hold(holding); }
        CHECK(mpv.answers(1, limit) == QList<int>({holding}) && mpv.goesOn());

        // The queue fills up while mpv is held. Then nothing more can be sent, not even what holds it. mpv is late, so it
        // hasn't come to the first hold yet when the next one begins.
        int sent = 0;
        CHECK(mpv.stall() >= 0);
        {
            const auto held = mpv.requests->hold(holding);
            while (sent < 100000 && mpv.jump(20) >= 0) ++sent;
            CHECK(sent > 0 && sent < 100000 && mpv.drop() == MPV_ERROR_EVENT_QUEUE_FULL);
        }
        {
            const auto held = mpv.requests->hold(holding);
            CHECK(mpv.drop() == MPV_ERROR_EVENT_QUEUE_FULL);
            // By now it's in the first one, and waits for this lock.
            QThread::msleep(300);
        }
        CHECK(mpv.goesOn() && mpv.answers(sent + 2, limit).size() == sent + 2);
        mpv.readRest();
        {
            const auto held = mpv.requests->hold(holding);
            CHECK(mpv.drop() >= 0 && mpv.jump(20) >= 0 && mpv.answers(1, 50).isEmpty());
        }
        CHECK(mpv.answers(3, limit) == QList<int>({holding, dropping, jumping}) && mpv.goesOn());
        qInfo("PASS mpv goes on when a request can't be sent");
    }

    // Whatever comes right after the requests: another file, none, or the end of mpv, also while the file is still opening.
    for (int round = 0; round < 60; ++round) {
        Mpv mpv;
        CHECK(mpv.load(video) >= 0);
        if (round % 2) CHECK(mpv.reaches(MPV_EVENT_FILE_LOADED));
        {
            const auto held = mpv.requests->hold(holding);
            CHECK(mpv.drop() >= 0);
            QThread::usleep(round * 50);
            CHECK(mpv.jump(20) >= 0);
        }
        const char *stop[] = {"stop", nullptr};
        if (round % 3 == 1) CHECK(mpv.load(video) >= 0 && mpv.goesOn());
        if (round % 3 == 2) CHECK(mpv_command(mpv.handle.get(), stop) >= 0 && mpv.goesOn());
    }
    qInfo("PASS files and mpv can close right after such requests");
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    std::setlocale(LC_NUMERIC, "C");
    QTemporaryDir folder;
    CHECK(folder.isValid());
    const auto video = folder.filePath("Video.mkv");
    CHECK(QProcess::execute("ffmpeg", {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "testsrc=size=160x90:rate=24:duration=60", "-f", "lavfi",
        "-i", "sine=duration=60", "-c:v", "libx264", "-preset", "ultrafast", "-pix_fmt", "yuv420p", "-c:a", "aac", video}) == 0);
    return run(video.toUtf8());
}
