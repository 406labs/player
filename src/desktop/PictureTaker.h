#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mpv/render.h>
#include <mutex>
#include <thread>
#include <utility>

// mpv hands over a picture and then waits until somebody takes it, for up to 200 ms. After a file has opened or a jump has
// landed, it answers nobody meanwhile. So when the window's thread asks something then, the two wait for each other. When
// mpv draws in software, any thread can take the picture. This one does so at once, and the window draws it afterwards.
class PictureTaker {
public:
    // Calls ready in the other thread whenever there's something to draw.
    PictureTaker(mpv_render_context *context, std::function<void()> ready) : context(context), ready(std::move(ready)) {
        ++running;
        const auto alone = drawing();
        mpv_render_context_set_update_callback(context, [](void *taker) { static_cast<PictureTaker *>(taker)->wake(); }, this);
    }
    ~PictureTaker() {
        {
            const auto alone = drawing();
            mpv_render_context_set_update_callback(context, nullptr, nullptr);
        }
        {
            const std::lock_guard locked(lock);
            done = true;
        }
        changed.notify_all();
        thread.join();
        --running;
    }
    // mpv allows only one mpv_render call at a time, so keep this for as long as the window draws.
    std::unique_lock<std::mutex> drawing() { return std::unique_lock(rendering); }
    // Whether there was a new picture since the last call. Only while drawing.
    bool took() { return std::exchange(fresh, false); }

    // How many of these there are.
    static inline std::atomic<int> running = 0;

private:
    // mpv calls this, and doesn't allow anything else in it.
    void wake() {
        {
            const std::lock_guard locked(lock);
            waiting = true;
        }
        changed.notify_all();
    }
    void work() {
        for (;;) {
            {
                std::unique_lock locked(lock);
                changed.wait(locked, [this] { return waiting || done; });
                if (done) break;
                waiting = false;
            }
            {
                const auto alone = drawing();
                if (mpv_render_context_update(context) & MPV_RENDER_UPDATE_FRAME) {
                    int skip = 1, block = 0;
                    mpv_render_param params[] = {{MPV_RENDER_PARAM_SKIP_RENDERING, &skip},
                        {MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &block}, {MPV_RENDER_PARAM_INVALID, nullptr}};
                    mpv_render_context_render(context, params);
                    fresh = true;
                }
            }
            ready();
        }
    }

    mpv_render_context *const context;
    const std::function<void()> ready;
    std::mutex rendering, lock;
    std::condition_variable changed;
    bool fresh = false, waiting = false, done = false;
    // Starts last, because it uses everything above.
    std::thread thread{[this] { work(); }};
};
