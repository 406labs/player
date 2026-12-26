// Stops PipeWire threads that have only just started, as mpv does when it can't connect.
#include <csignal>
#include <cstdio>
#include <dlfcn.h>
#include <unistd.h>

struct pw_thread_loop;
extern "C" int pw_thread_loop_start(pw_thread_loop *loop);
extern "C" void pw_thread_loop_stop(pw_thread_loop *loop);

int main() {
    // Exits 77 where PipeWire or its plugins aren't installed.
    void *library = dlopen("libpipewire-0.3.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!library) return 77;
    const auto find = [library](const char *name) { return dlsym(library, name); };
    const auto init = reinterpret_cast<void (*)(int *, char ***)>(find("pw_init"));
    const auto create = reinterpret_cast<pw_thread_loop *(*)(const char *, const void *)>(find("pw_thread_loop_new"));
    const auto lock = reinterpret_cast<void (*)(pw_thread_loop *)>(find("pw_thread_loop_lock"));
    const auto unlock = reinterpret_cast<void (*)(pw_thread_loop *)>(find("pw_thread_loop_unlock"));
    const auto destroy = reinterpret_cast<void (*)(pw_thread_loop *)>(find("pw_thread_loop_destroy"));
    if (!init || !create || !lock || !unlock || !destroy) return 77;
    // Libraries reach these two only if the executable exports them.
    if (dlsym(RTLD_DEFAULT, "pw_thread_loop_start") != reinterpret_cast<void *>(&pw_thread_loop_start) ||
        dlsym(RTLD_DEFAULT, "pw_thread_loop_stop") != reinterpret_cast<void *>(&pw_thread_loop_stop)) {
        std::fputs("PipeWire's own functions are still in use\n", stderr);
        return 1;
    }
    std::signal(SIGALRM, [](int) {
        constexpr char message[] = "A PipeWire thread never stopped\n";
        [[maybe_unused]] const auto written = write(STDERR_FILENO, message, sizeof message - 1);
        _exit(1);
    });
    alarm(60);
    init(nullptr, nullptr);
    // Without the wait this stalled within 200 rounds.
    for (int i = 0; i < 2000; ++i) {
        auto *loop = create("test", nullptr);
        if (!loop) return i ? 1 : 77;
        lock(loop);
        const int started = pw_thread_loop_start(loop);
        unlock(loop);
        if (started < 0) return 1;
        pw_thread_loop_stop(loop);
        destroy(loop);
    }
}
