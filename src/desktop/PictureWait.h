#pragma once
// mpv hands over a picture and then waits until it's taken, for up to 200 ms. After a file has opened or a jump has landed, it
// answers nobody meanwhile. Pictures are taken through the window's thread, so if that one waits for mpv, both stand still. That's
// why it waits here instead: it goes on taking pictures, and draws the last one afterwards.
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <type_traits>
#include <utility>

class PictureWait {
public:
    // The thread that calls this takes pictures while it waits, with this function. That can also ask another thread to, and return.
    static void setTake(std::function<void()> take) {
        auto &all = state();
        const std::lock_guard locked(all.lock);
        all.take = std::move(take);
        all.window = std::this_thread::get_id();
    }
    // mpv has a picture. It says so in a thread of its own.
    static void ready() {
        auto &all = state();
        const std::lock_guard locked(all.lock);
        all.picture = true;
        all.changed.notify_all();
    }
    // Calls something that can need mpv, and returns its result. Any other thread just waits.
    template<typename Call>
    static std::invoke_result_t<Call &> during(Call call) {
        if (!takesPictures()) return call();
        std::optional<std::invoke_result_t<Call &>> result;
        run([&] { result.emplace(call()); });
        return std::move(*result);
    }

private:
    struct State {
        std::mutex lock;
        std::condition_variable changed;
        std::function<void()> take;
        std::thread::id window;
        // For the thread that makes the calls, which stays for the next one.
        std::function<void()> call;
        bool started = false, picture = false;
    };
    // Never deleted, since that thread and mpv can still use it while Player quits.
    static State &state() {
        static State &all = *new State;
        return all;
    }
    static bool takesPictures() {
        auto &all = state();
        const std::lock_guard locked(all.lock);
        // Taking a picture can't wait for another one.
        return all.take && all.window == std::this_thread::get_id() && !all.call;
    }
    static void run(std::function<void()> call) {
        auto &all = state();
        std::unique_lock locked(all.lock);
        if (!std::exchange(all.started, true)) std::thread(makeCalls).detach();
        all.call = std::move(call);
        all.changed.notify_all();
        for (;;) {
            all.changed.wait(locked, [&] { return !all.call || all.picture; });
            if (!all.call) return;
            all.picture = false;
            const auto take = all.take;
            locked.unlock();
            take();
            locked.lock();
        }
    }
    static void makeCalls() {
        auto &all = state();
        std::unique_lock locked(all.lock);
        for (;;) {
            all.changed.wait(locked, [&] { return bool(all.call); });
            const auto call = all.call;
            locked.unlock();
            call();
            locked.lock();
            all.call = nullptr;
            all.changed.notify_all();
        }
    }
};
