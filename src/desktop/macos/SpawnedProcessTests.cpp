#include "SpawnedProcess.h"
#include <QElapsedTimer>
#include <QProcess>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "Line %d: %s\n", __LINE__, #condition); return 1; } } while (false)

// fork() runs this handler and posix_spawn() doesn't, so it tells them apart.
static std::atomic_int forks{0};
static void countFork() { ++forks; }

static int openFiles() {
    int count = 0;
    for (int file = 0; file < 256; ++file) count += fcntl(file, F_GETFD) != -1;
    return count;
}

static SpawnedProcess::Result shell(const QString &script, const QStringList &arguments = {}, qint64 limitMs = 20000) {
    return SpawnedProcess::run("/bin/sh", QStringList{"-c", script, "sh"} + arguments, [limitMs] { return limitMs; });
}

int main() {
    CHECK(!pthread_atfork(countFork, nullptr, nullptr));
    CHECK(QProcess::execute("/usr/bin/true", {}) == 0);
    CHECK(forks == 1);
    forks = 0;
    const int before = openFiles();

    // Arguments arrive as written, and only a clean exit counts.
    const auto good = shell("printf '%s|' \"$@\" >&2; echo ignored", {"/Films/Año 1/It's \"here\".mkv", "", "57%"});
    CHECK(good.ok);
    CHECK(QString::fromUtf8(good.error).normalized(QString::NormalizationForm_C) ==
          QString::fromUtf8("/Films/Año 1/It's \"here\".mkv||57%|"));
    const auto failed = shell("echo 'Not authorized to send Apple events to Finder. (-1743)' >&2; exit 1");
    CHECK(!failed.ok && failed.error.contains("-1743"));
    const auto crashed = shell("kill -SEGV $$");
    CHECK(!crashed.ok && crashed.error.isEmpty());
    CHECK(!SpawnedProcess::run("/nonexistent/program", {}, [] { return 20000; }).ok);

    // More than a pipe holds, and a program that closes its standard error long before it ends.
    const auto verbose = shell("i=0; while [ $i -lt 3000 ]; do echo 0123456789012345678901234567890123456789 >&2; i=$((i+1)); done");
    CHECK(verbose.ok && verbose.error.size() == 3000 * 41);
    CHECK(shell("exec 2>&-; sleep 0.3").ok);
    // No input to wait for, and SIGPIPE isn't left ignored.
    CHECK(shell("cat").ok);
    CHECK(std::signal(SIGPIPE, SIG_IGN) != SIG_ERR);
    CHECK(!shell("kill -PIPE $$").ok);

    // A stuck program is killed, but what it said first is kept.
    QElapsedTimer elapsed;
    elapsed.start();
    const auto stuck = shell("trap '' TERM; echo waiting >&2; exec sleep 30", {}, 400);
    CHECK(!stuck.ok && stuck.error == "waiting\n");
    CHECK(elapsed.elapsed() >= 400 && elapsed.elapsed() < 5000);
    // Quitting shortens the limit while the program runs.
    elapsed.start();
    const auto shortened = SpawnedProcess::run("/bin/sleep", {"30"}, [&] { return elapsed.elapsed() < 500 ? 90000 : 600; });
    CHECK(!shortened.ok);
    CHECK(elapsed.elapsed() >= 600 && elapsed.elapsed() < 5000);

    // Only a program that should outlive Player gets a session of its own.
    for (const bool own : {false, true}) {
        const pid_t sleeper = SpawnedProcess::start("/bin/sleep", {"30"}, -1, -1, -1, {}, own);
        CHECK(sleeper > 0 && getsid(sleeper) == (own ? sleeper : getsid(0)));
        CHECK(!kill(sleeper, SIGKILL) && waitpid(sleeper, nullptr, 0) == sleeper);
    }

    CHECK(forks == 0);
    CHECK(openFiles() == before);
    // Every program was collected, so none stays behind as a zombie.
    CHECK(waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD);
    return 0;
}
