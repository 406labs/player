// Runs itself again as a small Player that quits, also while a thread waits for a drive that never answers.
#include "MediaExtraction.h"
#include "Quitting.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QFile>
#include <QLockFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QThreadPool>
#include <atomic>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (false)

namespace {
constexpr int exitCode = 7;

void note(const QString &path) {
    QFile file(path);
    if (!file.open(QFile::WriteOnly)) qFatal("Can't write a file");
}

// Stands in for an FFmpeg that Player started.
int work(const QString &folder) {
    QLockFile working(folder + "/working");
    if (!working.lock()) return 1;
    note(folder + "/started");
    QThread::sleep(beyondPatience);
    return 0;
}

// Has a thread that uses its memory, and waits for it as everything in Player does.
class Owner {
public:
    Owner(QThreadPool &pool, bool stuck, const QString &folder) : pool(pool) {
        pool.start([this, stuck, folder] {
            while (stuck || !closing) {
                if (memory != 1) note(folder + "/freed");
                QThread::msleep(1);
            }
        });
    }
    ~Owner() {
        closing = true;
        pool.waitForDone();
        memory = 0;
    }
private:
    QThreadPool &pool;
    std::atomic_bool closing{false};
    std::atomic_int memory{1};
};

int play(QCoreApplication &app, const QString &how, const QString &folder) {
    const auto cleaned = qScopeGuard([folder] { note(folder + "/cleaned"); });
    // Goes only after the thread, so a stuck one keeps it from being stopped here.
    QObject jobs;
    auto *program = new MediaProcess(&jobs);
    MediaExtraction::whenRoom(program, {}, [&] { program->start(app.applicationFilePath(), {"work", folder}); });
    QThreadPool own;
    const Owner owner(how == "global" ? *QThreadPool::globalInstance() : own, how != "fine", folder);
    if (!waitUntil([&] { return QFile::exists(folder + "/started"); }, {})) return 1;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [folder] { note(folder + "/saved"); });
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
    const int code = app.exec() + exitCode;
    Quitting::limit(code);
    return code;
}

int quits(const QString &how, const QString &folder) {
    CHECK(QDir().mkpath(folder));
    QProcess player;
    player.setProcessChannelMode(QProcess::ForwardedChannels);
    player.start(QCoreApplication::applicationFilePath(), {how, folder});
    CHECK(waitUntil([&] { return QFile::exists(folder + "/saved"); }, {}));
    QElapsedTimer clock;
    clock.start();
    // About a second, and more only for a slow computer.
    if (!player.waitForFinished(10 * Quitting::patience)) {
        qCritical("Player hasn't quit after %lld ms", clock.elapsed());
        player.kill();
        player.waitForFinished();
        return 1;
    }
    CHECK(player.exitStatus() == QProcess::NormalExit && player.exitCode() == exitCode);
    // Everything is cleaned up when nothing is stuck. Memory that is in use never goes.
    CHECK(QFile::exists(folder + "/cleaned") == (how == "fine"));
    CHECK(!QFile::exists(folder + "/freed"));
    // The program has ended too.
    QLockFile working(folder + "/working");
    CHECK(waitUntil([&] { return working.tryLock(); }, {}));
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto arguments = app.arguments();
    if (arguments.size() == 3) return arguments[1] == "work" ? work(arguments[2]) : play(app, arguments[1], arguments[2]);
    QTemporaryDir folder;
    CHECK(folder.isValid());
    int failed = 0;
    for (const QString how : {"fine", "own", "global"}) {
        if (!quits(how, folder.filePath(how))) continue;
        qCritical().noquote() << "FAIL" << how;
        ++failed;
    }
    return failed;
}
