#include "MediaProcess.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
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
    for (int file = 0; file < 1024; ++file) count += fcntl(file, F_GETFD) != -1;
    return count;
}
static bool noChildren() { return waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD; }

// Everything a program did, in order: r for output, e for an error and f for the end.
struct Log {
    QString events;
    QByteArray output, errors;
    int code = -1;
    QProcess::ExitStatus status = QProcess::NormalExit;
    QProcess::ProcessError error = QProcess::UnknownError;
};
static void follow(MediaProcess &process, Log &log) {
    QObject::connect(&process, &MediaProcess::readyReadStandardOutput, &process, [&] {
        if (!log.events.endsWith('r')) log.events += 'r';
        log.output += process.readAllStandardOutput();
    });
    QObject::connect(&process, &MediaProcess::errorOccurred, &process, [&](QProcess::ProcessError error) {
        log.events += 'e';
        log.error = error;
    });
    QObject::connect(&process, &MediaProcess::finished, &process, [&](int code, QProcess::ExitStatus status) {
        log.events += 'f';
        log.code = code;
        log.status = status;
        log.errors = process.readAllStandardError();
    });
}
static const QStringList script(const QString &text) { return {"-c", text}; }
template<typename Condition>
static bool until(Condition condition, int limitMs = 20000) {
    QElapsedTimer elapsed;
    elapsed.start();
    while (!condition() && elapsed.elapsed() < limitMs) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents | QEventLoop::AllEvents, 50);
    return condition();
}
// With the event loop, or only by waiting as worker threads do.
static Log run(const QString &program, const QStringList &arguments, bool wait) {
    Log log;
    MediaProcess process;
    follow(process, log);
    process.start(program, arguments);
    if (wait) process.waitForFinished();
    else until([&] { return process.state() == QProcess::NotRunning; });
    return log;
}

static int behaves(bool wait) {
    const auto good = run("/bin/sh", script("printf 'a|%s' 'It'\"'\"'s \"ñ\"'; echo why >&2; exit 3"), wait);
    CHECK(good.events == "rf" && good.errors == "why\n");
    CHECK(QString::fromUtf8(good.output).normalized(QString::NormalizationForm_C) == QString::fromUtf8("a|It's \"ñ\""));
    CHECK(good.code == 3 && good.status == QProcess::NormalExit);
    // Found in PATH. No input to wait for.
    CHECK(run("cat", {}, wait).events == "f");
    for (const auto *missing : {"/nonexistent/program", "no-such-program"}) {
        const auto failed = run(missing, {}, wait);
        CHECK(failed.events == "e" && failed.error == QProcess::FailedToStart);
    }
    const auto crashed = run("/bin/sh", script("echo part; kill -SEGV $$"), wait);
    CHECK(crashed.events == "ref" && crashed.error == QProcess::Crashed && crashed.output == "part\n");
    CHECK(crashed.status == QProcess::CrashExit && crashed.code == SIGSEGV);
    // Far more than the pipes hold, on both at once, and still complete when it ends.
    const auto large = run("/bin/sh", script("head -c 3000000 /dev/zero >&2; head -c 40000000 /dev/zero; head -c 200000 /dev/zero >&2; echo end"), wait);
    CHECK(large.events == "rf" && large.output.size() == 40000004 && large.output.endsWith("end\n") && large.errors.size() == 3200000);
    // It closes its output long before it ends.
    CHECK(run("/bin/sh", script("exec >&- 2>&-; sleep 0.3; exit 4"), wait).code == 4);
    // A program left behind by the first one holds its output open.
    QElapsedTimer elapsed;
    elapsed.start();
    CHECK(run("/bin/sh", script("sleep 5 & echo started"), wait).output == "started\n" && elapsed.elapsed() < 4000);
    return 0;
}

// What it's given to read, and where it runs and writes.
static int channels(bool wait) {
    QTemporaryDir dir;
    const auto read = [&](const QString &name) {
        QFile file(dir.filePath(name));
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray("missing");
    };
    const auto end = [&](MediaProcess &process) {
        return wait ? process.waitForFinished() : until([&] { return process.state() == QProcess::NotRunning; });
    };
    for (const int size : {0, 20, 5000000}) {
        Log log;
        MediaProcess process;
        follow(process, log);
        process.start("cat", {}, QIODevice::ReadWrite);
        CHECK(process.processId() > 0);
        process.write(QByteArray(size, 'x'));
        process.write("end");
        process.closeWriteChannel();
        process.write("late");
        CHECK(end(process) && process.processId() == 0);
        CHECK(log.events == "rf" && log.code == 0 && log.output == QByteArray(size, 'x') + "end");
    }
    // It ends, or closes its input, without reading what it's sent. SIGPIPE mustn't reach Player.
    CHECK(std::signal(SIGPIPE, SIG_DFL) != SIG_ERR);
    for (const auto *text : {"exit 3", "exec <&-; sleep 0.3; exit 3"}) {
        Log log;
        MediaProcess process;
        follow(process, log);
        process.start("/bin/sh", script(text), QIODevice::ReadWrite);
        process.write(QByteArray(5000000, 'x'));
        if (!wait) QThread::msleep(50);
        process.write("more");
        process.closeWriteChannel();
        CHECK(end(process) && log.events == "f" && log.code == 3);
    }
    // One that waits for more input can be killed.
    MediaProcess waiting;
    waiting.start("cat", {}, QIODevice::ReadWrite);
    CHECK(!waiting.waitForFinished(50));
    waiting.kill();
    CHECK(end(waiting) && waiting.exitStatus() == QProcess::CrashExit);

    MediaProcess files;
    files.setWorkingDirectory(dir.path());
    files.setStandardOutputFile(dir.filePath("output"));
    files.setStandardErrorFile(dir.filePath("errors"));
    for (const auto *word : {"longer", "short"}) {
        files.start("/bin/sh", script(QString("echo %1; echo why >&2; pwd -P > folder").arg(word)));
        CHECK(end(files) && files.exitCode() == 0);
        CHECK(read("output") == QByteArray(word) + '\n' && read("errors") == "why\n");
        CHECK(read("folder").trimmed() == QFile::encodeName(QFileInfo(dir.path()).canonicalFilePath()));
        CHECK(files.readAllStandardOutput().isEmpty() && files.readAllStandardError().isEmpty());
    }
    for (const bool folder : {true, false}) {
        Log log;
        MediaProcess process;
        follow(process, log);
        if (folder) process.setWorkingDirectory(dir.filePath("none"));
        else process.setStandardErrorFile(dir.filePath("none/errors"));
        process.start("/usr/bin/true", {});
        CHECK(!process.waitForStarted() && log.events == "e" && log.error == QProcess::FailedToStart);
    }

    MediaProcess lines;
    QByteArrayList got;
    QByteArray errors;
    QObject::connect(&lines, &MediaProcess::readyReadStandardOutput, &lines, [&] { while (lines.canReadLine()) got << lines.readLine(); });
    QObject::connect(&lines, &MediaProcess::readyReadStandardError, &lines, [&] { errors += lines.readAllStandardError(); });
    lines.start("/bin/sh", script("printf 'a\\nb'; echo one >&2; sleep 0.1; printf 'c\\n\\nrest'; echo two >&2"));
    CHECK(end(lines) && got == QByteArrayList({"a\n", "bc\n", "\n"}) && errors == "one\ntwo\n");
    CHECK(!lines.canReadLine() && lines.readLine() == "rest" && lines.readLine().isEmpty());
    // The receiver of the last errors deletes it.
    auto *gone = new MediaProcess;
    bool deleted = false;
    QObject::connect(gone, &QObject::destroyed, gone, [&] { deleted = true; });
    QObject::connect(gone, &MediaProcess::readyReadStandardError, gone, [&] { delete gone; });
    gone->start("/bin/sh", script("echo x >&2; echo y"));
    if (wait) gone->waitForFinished();
    CHECK(until([&] { return deleted; }) && noChildren());
    return 0;
}

static int inherits() {
    // Ignored and blocked signals, and Player's files, stay with Player.
    CHECK(std::signal(SIGPIPE, SIG_IGN) != SIG_ERR && std::signal(SIGTERM, SIG_IGN) != SIG_ERR);
    sigset_t blocked, before;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGUSR1);
    CHECK(!pthread_sigmask(SIG_BLOCK, &blocked, &before));
    // Without FD_CLOEXEC, and with a number that ls doesn't reach itself.
    const int file = fcntl(STDERR_FILENO, F_DUPFD, 200);
    CHECK(file >= 200);
    for (const auto *name : {"PIPE", "TERM", "USR1"})
        CHECK(run("/bin/sh", script(QString("kill -%1 $$").arg(name)), true).status == QProcess::CrashExit);
    const auto files = run("/bin/ls", {"/dev/fd"}, true).output.split('\n');
    CHECK(files.contains("0") && files.contains("1") && files.contains("2") && !files.contains(QByteArray::number(file)));
    ::close(file);
    CHECK(!pthread_sigmask(SIG_SETMASK, &before, nullptr));
    std::signal(SIGTERM, SIG_DFL);
    return 0;
}

static int stops() {
    Log log;
    {
        // Killed while its output is still arriving.
        MediaProcess process;
        follow(process, log);
        process.start("/usr/bin/yes", {});
        CHECK(process.waitForStarted() && process.state() == QProcess::Running);
        CHECK(until([&] { return log.output.size() > 1000000; }));
        CHECK(log.events == "r");
        process.kill();
        CHECK(until([&] { return process.state() == QProcess::NotRunning; }));
        CHECK(log.events == "ref" && log.status == QProcess::CrashExit && log.code == SIGKILL);
        CHECK(!process.waitForFinished());
        // Killing after the end does nothing. The next program starts clean.
        process.kill();
        log = {};
        process.setStandardErrorFile(MediaProcess::nullDevice());
        process.start("/bin/sh", script("echo dropped >&2; echo next"));
        CHECK(!process.waitForFinished(0) || log.events == "rf");
        CHECK(until([&] { return process.state() == QProcess::NotRunning; }));
        CHECK(log.events == "rf" && log.output == "next\n" && log.errors.isEmpty() && log.code == 0);
        // A wait that is too short leaves the program running.
        process.start("/bin/sleep", {"30"});
        CHECK(!process.waitForFinished(50) && process.state() == QProcess::Running);
        process.kill();
        CHECK(process.waitForFinished(5000));
    }
    // Deleted while the program runs, before it could fail to start, and inside each signal.
    QElapsedTimer elapsed;
    elapsed.start();
    auto *busy = new MediaProcess;
    busy->start("/usr/bin/yes", {});
    CHECK(busy->waitForStarted());
    delete busy;
    CHECK(noChildren() && elapsed.elapsed() < 5000);
    auto *missing = new MediaProcess;
    missing->start("/nonexistent/program", {});
    delete missing;
    for (bool wait : {false, true}) {
        for (int signal = 0; signal < 3; ++signal) {
            auto *process = new MediaProcess;
            bool gone = false;
            const auto remove = [&, process] { delete process; gone = true; };
            if (signal == 0) QObject::connect(process, &MediaProcess::readyReadStandardOutput, process, remove);
            if (signal == 1) QObject::connect(process, &MediaProcess::errorOccurred, process, remove);
            if (signal == 2) QObject::connect(process, &MediaProcess::finished, process, remove);
            process->start("/bin/sh", script("echo out; kill -KILL $$"));
            if (wait) process->waitForFinished();
            CHECK(until([&] { return gone; }));
            CHECK(noChildren());
        }
        // Starting the next program inside finished(), as previews do, and ending one inside readyRead.
        MediaProcess chain;
        int left = 20;
        QObject::connect(&chain, &MediaProcess::finished, &chain, [&] { if (--left) chain.start("/usr/bin/true", {}); });
        chain.start("/usr/bin/true", {});
        if (wait) while (left) chain.waitForFinished();
        CHECK(until([&] { return !left; }));
        MediaProcess nested;
        int ends = 0;
        QObject::connect(&nested, &MediaProcess::readyReadStandardOutput, &nested, [&] { nested.kill(); nested.waitForFinished(); });
        QObject::connect(&nested, &MediaProcess::finished, &nested, [&] { ++ends; });
        nested.start("/usr/bin/yes", {});
        if (wait) nested.waitForFinished();
        CHECK(until([&] { return ends > 0; }) && ends == 1 && nested.state() == QProcess::NotRunning);
    }
    return 0;
}

// Many programs that end at once, are killed at any moment, or run side by side.
static int repeats() {
    Log log;
    MediaProcess process;
    follow(process, log);
    for (int i = 0; i < 300; ++i) {
        log = {};
        process.start(i % 3 ? "/bin/echo" : "/usr/bin/yes", {"x"});
        if (i % 3 == 0) {
            if (i % 2) QThread::usleep(i * 10);
            process.kill();
        }
        if (i % 2) process.waitForFinished();
        else CHECK(until([&] { return process.state() == QProcess::NotRunning; }));
        CHECK(log.events.endsWith('f') && log.events.count('f') == 1);
        CHECK(i % 3 == 0 || (log.output == "x\n" && log.code == 0));
    }
    std::vector<std::unique_ptr<MediaProcess>> many;
    int ended = 0;
    for (int i = 0; i < 40; ++i) {
        auto &next = many.emplace_back(std::make_unique<MediaProcess>());
        QObject::connect(next.get(), &MediaProcess::finished, next.get(), [&, i, process = next.get()](int code) {
            if (code == i && process->readAllStandardOutput().size() == 100000) ++ended;
        });
        next->start("/bin/sh", script(QString("head -c 100000 /dev/zero; exit %1").arg(i)));
    }
    CHECK(until([&] { return ended == 40; }));
    return 0;
}

// A thread that doesn't wait for its program any longer leaves it to another.
static int moves() {
    MediaProcess *process = nullptr;
    const std::unique_ptr<QThread> thread(QThread::create([&] {
        process = new MediaProcess;
        process->start("/bin/sh", script("sleep 0.3; echo late; exit 3"));
        process->moveToThread(QCoreApplication::instance()->thread());
    }));
    thread->start();
    CHECK(thread->wait() && process->state() == QProcess::Running);
    const std::unique_ptr<MediaProcess> owner(process);
    Log log;
    follow(*process, log);
    CHECK(until([&] { return process->state() == QProcess::NotRunning; }));
    CHECK(log.events == "rf" && log.output == "late\n" && log.code == 3);
    return 0;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    CHECK(!pthread_atfork(countFork, nullptr, nullptr));
    // The event loop opens files of its own on first use.
    CHECK(run("/usr/bin/true", {}, false).events == "f");
    const int before = openFiles();
    if (behaves(false) || behaves(true) || channels(false) || channels(true) || inherits() || stops() || repeats() || moves()) return 1;
    // Worker threads have no event loop.
    int result = 1;
    pthread_t thread;
    CHECK(!pthread_create(&thread, nullptr, [](void *out) -> void * { *static_cast<int *>(out) = behaves(true) || channels(true); return nullptr; }, &result));
    CHECK(!pthread_join(thread, nullptr) && !result);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(forks == 0);
    CHECK(noChildren());
    CHECK(openFiles() == before);
    return 0;
}
