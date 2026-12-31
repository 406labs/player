// Programs that never end, stopped at different points. Only one that has given its exit code counts as done.
#include "MediaExtraction.h"
#include "TestWait.h"
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
extern "C" __declspec(dllimport) void cleanUpTakes(DWORD msecs);
#endif

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
// Far more than a pipe holds.
const QByteArray result = "{" + QByteArray(5000000, 'x') + "}";
// What Player gives most programs, and long enough for it to wrongly take one as done.
constexpr int usual = 45000, limit = 5000;

// Stands in for ffprobe, and for an FFmpeg that writes a file.
int program(const QString &where, int code, const QString &file) {
#ifdef Q_OS_WIN
    if (where == "clean-up") cleanUpTakes(INFINITE);
    // About when Player stops waiting for it.
    if (where == "slow clean-up") cleanUpTakes(1500);
#endif
    const auto size = size_t(where == "middle" ? result.size() / 2 : where == "start" ? 0 : result.size());
    // The C library sends the end of both while the program ends. The file stays open.
    std::fwrite(result.constData(), 1, size, stdout);
    if (!file.isEmpty()) {
        // N keeps the next program from holding it open too.
        auto *out = std::fopen(QFile::encodeName(file).constData(), "wbN");
        if (!out || std::fwrite(result.constData(), 1, size, out) != size) return 90;
        // This one still works when the first is ended.
        if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {"later", file + ".later"})) return 91;
    }
    if (where != "start" && where != "middle" && where != "end") return code;
    std::fflush(stdout);
    QThread::sleep(beyondPatience);
    return code;
}

QStringList stuck(const QString &where, int code = 0, const QString &file = {}) { return {"stuck", where, QString::number(code), file}; }

// The three ways Player runs a program. Each answers with what counts as its result.
struct Run {
    bool over = false;
    QByteArray output;
    qint64 took = 0;
};
// All at once, as most of them take until their limit.
struct Runs {
    const QString where;
    QObject owner;
    MediaProcess *programs[2]{};
    Run whole, streamed, waited;
    std::unique_ptr<QThread> thread;
    QElapsedTimer clock;

    Runs(const QString &where, int code, int limit) : where(where + ' ' + QString::number(code)) {
        const auto self = QCoreApplication::applicationFilePath();
        const auto args = stuck(where, code);
        clock.start();
        MediaExtraction::run(&owner, programs[0], self, args, [this](const QByteArray &output) { whole = {true, output, clock.elapsed()}; }, limit);
        // stream() only starts FFmpeg, so this does what the others that listen to a program do.
        auto *task = programs[1] = new MediaProcess(&owner);
        auto *timer = new QTimer(task);
        const auto finish = [this](bool ok) {
            const auto output = programs[1]->readAllStandardOutput();
            MediaExtraction::stop(programs[1]);
            streamed = {true, ok ? output : QByteArray(), clock.elapsed()};
        };
        QObject::connect(task, &MediaProcess::finished, &owner, [finish](int code, QProcess::ExitStatus status) { finish(!code && status == QProcess::NormalExit); });
        QObject::connect(timer, &QTimer::timeout, &owner, [finish] { finish(false); });
        timer->start(limit);
        MediaExtraction::start(task, self, args);
        thread.reset(QThread::create([this, self, args, limit] {
            auto *process = new MediaProcess;
            QByteArray output;
            const QDeadlineTimer end(limit);
            bool ended = false;
            if (MediaExtraction::startAndBlock(process, self, args, [&] { return end.hasExpired(); }) && process->waitForStarted())
                while (!ended && !end.hasExpired()) {
                    ended = process->waitForFinished(50) || process->state() == QProcess::NotRunning;
                    output += process->readAllStandardOutput();
                }
            const bool ok = ended && !process->exitCode() && process->exitStatus() == QProcess::NormalExit;
            MediaExtraction::stop(process);
            waited = {true, ok ? output : QByteArray(), clock.elapsed()};
        }));
        thread->start();
    }
    ~Runs() { thread->wait(); }
    bool over() const { return whole.over && streamed.over && thread->isFinished(); }
    bool all(const QByteArray &expected) const {
        for (const auto *run : {&whole, &streamed, &waited}) {
            if (run->output == expected) continue;
            qCritical() << where << "in ms:" << whole.took << streamed.took << waited.took << "bytes:" << whole.output.size() << streamed.output.size() << waited.output.size();
            return false;
        }
        return true;
    }
    qint64 slowest() const { return std::max({whole.took, streamed.took, waited.took}); }
};
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.value(1) == "stuck") return program(args.value(2), args.value(3).toInt(), args.value(4));
    if (args.value(1) == "later") {
        QThread::sleep(3);
        QFile file(args.value(2));
        return file.open(QFile::WriteOnly) && file.write("done") == 4 ? 0 : 1;
    }

    Runs good("nowhere", 0, usual), bad("nowhere", 3, usual);
    // Nothing, half and even everything: without an exit code, none of it counts.
    Runs start("start", 0, limit), middle("middle", 0, limit), complete("end", 0, limit);
    CHECK(waitUntil([&] { return good.over() && bad.over() && start.over() && middle.over() && complete.over(); }, {}));
    CHECK(good.all(result) && bad.all({}));
    CHECK(start.all({}) && middle.all({}) && complete.all({}));

#ifdef Q_OS_WIN
    {
        Runs done("clean-up", 0, usual), failed("clean-up", 3, usual), slow("slow clean-up", 0, usual);
        // Windows says 259 for a program that still runs, so one that ends with it can't be told apart.
        Runs unknown("clean-up", STILL_ACTIVE, limit);
        CHECK(waitUntil([&] { return done.over() && failed.over() && slow.over() && unknown.over(); }, {&done.owner, &failed.owner, &slow.owner}));
        CHECK(done.all(result) && failed.all({}) && slow.all(result) && unknown.all({}));
        // It didn't take until the limit to find out.
        CHECK(failed.slowest() < usual / 2);
        // They really were stuck.
        CHECK(unknown.waited.took >= limit && failed.waited.took >= 1000);
    }
    // To those who listen, each ended by itself, with its own code.
    QTemporaryDir folder;
    MediaProcess process;
    QStringList events;
    QObject::connect(&process, &MediaProcess::errorOccurred, &process, [&] { events << "error"; });
    QObject::connect(&process, &MediaProcess::finished, &process, [&](int code, QProcess::ExitStatus status) {
        events << QString("%1 %2").arg(code).arg(status == QProcess::NormalExit ? "ended" : "crashed");
    });
    const auto written = [](const QString &path) {
        QFile file(path);
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    };
    QStringList files;
    for (const QString where : {"nowhere", "slow clean-up", "clean-up"}) {
        for (const int code : {0, 7, int(STILL_ACTIVE)}) {
            if (where == "clean-up" && code == STILL_ACTIVE) continue;
            files << folder.filePath(QString::number(files.size()));
            const auto file = files.last(), moved = file + ".moved";
            events.clear();
            process.start(app.applicationFilePath(), stuck(where, code, file));
            // The output waits in the pipe meanwhile.
            QThread::msleep(300);
            CHECK(waitUntil([&] { return process.state() == QProcess::NotRunning; }, {}));
            // Windows doesn't move a file that a program still has open.
            CHECK(QFile::rename(file, moved) && written(moved) == result);
            const auto output = process.readAllStandardOutput();
            if (events != QStringList{QString("%1 ended").arg(code)} || output != result) {
                qCritical() << where << code << events << output.size() << "bytes";
                return 1;
            }
        }
    }
    // The programs that each of them started kept working.
    for (const auto &file : files) CHECK(waitUntil([&] { return written(file + ".later") == "done"; }, {}));
    // Deleted while the program runs.
    delete [&] { auto *running = new MediaProcess; running->start(app.applicationFilePath(), stuck("start")); running->waitForStarted(); return running; }();
    // The next program starts from the beginning.
    events.clear();
    process.start(app.applicationFilePath(), stuck("middle"));
    CHECK(process.waitForStarted() && !process.waitForFinished(3000) && process.state() == QProcess::Running);
    process.kill();
    CHECK(process.waitForFinished() && events == QStringList({"error", QString("%1 crashed").arg(process.exitCode())}));
#endif
    return 0;
}
