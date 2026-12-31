#pragma once
// Lets mpv take several requests as one. mpv goes on as soon as no request is waiting, so between two of them it can
// show a picture that the second one was meant to prevent. It accepts a list of commands only from a caller that waits
// for the answer. But the thread that takes the requests also reads files with key bindings. So Player first sends it
// one that is empty, and that only opens once everything else is sent. Only mpv waits, usually for microseconds.
#include <cstdint>
#include <mpv/client.h>
#include <mpv/stream_cb.h>
#include <mutex>

class HeldRequests {
public:
    // For one mpv, right after mpv_initialize. It has to outlive that mpv.
    explicit HeldRequests(mpv_handle *mpv) : mpv(mpv) {
        mpv_stream_cb_add_ro(mpv, "held", &sending, [](void *sending, char *, mpv_stream_cb_info *file) -> int {
            const std::lock_guard sent(*static_cast<std::mutex *>(sending));
            file->read_fn = [](void *, char *, std::uint64_t) -> std::int64_t { return 0; };
            file->close_fn = [](void *) {};
            return 0;
        });
    }
    HeldRequests(const HeldRequests &) = delete;
    HeldRequests &operator=(const HeldRequests &) = delete;

    // mpv takes nothing that's sent from here on until the lock is gone, and then everything before it goes on. Nothing
    // in between may wait for mpv, since then both would wait, even if this request can't be sent: mpv can still be at an
    // earlier one. The lock ends with its block, so mpv always goes on. If this request can't be sent, mpv takes the
    // others one by one.
    [[nodiscard]] std::unique_lock<std::mutex> hold(std::uint64_t reply) {
        std::unique_lock lock(sending);
        const char *file[] = {"load-input-conf", "held://", nullptr};
        mpv_command_async(mpv, reply, file);
        return lock;
    }

private:
    mpv_handle *mpv;
    std::mutex sending;
};
