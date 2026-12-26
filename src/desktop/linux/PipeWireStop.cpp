// PipeWire can miss the request to stop a thread that is only just starting. The thread then sleeps
// forever, and whoever stops it waits forever: mpv, and Player with it. It happens when PipeWire can't
// be reached, since mpv and ALSA's PipeWire plugin stop their thread as soon as connecting fails.
// The executable's own versions of these two functions take the place of PipeWire's in the whole
// process, and let the thread start before stopping it. No PipeWire release up to 1.6.8 has the fix.
#include <chrono>
#include <dlfcn.h>
#include <mutex>
#include <set>
#include <thread>

struct pw_loop;
struct pw_thread_loop;

namespace {
template <typename Function> Function original(const char *name) {
    // Whoever calls these has loaded PipeWire, but ALSA keeps its plugins out of the global scope.
    static void *library = dlopen("libpipewire-0.3.so.0", RTLD_LAZY | RTLD_NOLOAD);
    return library ? reinterpret_cast<Function>(dlsym(library, name)) : nullptr;
}
std::mutex mutex;
// Loops whose thread was started and not stopped yet.
std::set<pw_thread_loop *> &started() {
    static auto *loops = new std::set<pw_thread_loop *>;
    return *loops;
}
}

extern "C" __attribute__((visibility("default"), used)) int pw_thread_loop_start(pw_thread_loop *loop) {
    static const auto start = original<int (*)(pw_thread_loop *)>("pw_thread_loop_start");
    if (!start) return -1;
    const int result = start(loop);
    if (result >= 0) {
        const std::lock_guard lock(mutex);
        started().insert(loop);
    }
    return result;
}

extern "C" __attribute__((visibility("default"), used)) void pw_thread_loop_stop(pw_thread_loop *loop) {
    static const auto stop = original<void (*)(pw_thread_loop *)>("pw_thread_loop_stop");
    static const auto inner = original<pw_loop *(*)(pw_thread_loop *)>("pw_thread_loop_get_loop");
    static const auto check = original<int (*)(pw_loop *)>("pw_loop_check");
    if (!stop) return;
    bool running;
    {
        const std::lock_guard lock(mutex);
        running = started().erase(loop);
    }
    if (running && inner && check) {
        // Seen from here, this is 1 until the loop's thread has taken over.
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (check(inner(loop)) == 1 && std::chrono::steady_clock::now() < limit)
            std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
    stop(loop);
}
