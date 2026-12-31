#include "JobFolder.h"
#include "MediaProcess.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
bool write(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QFile::WriteOnly) && file.write(data) == data.size();
}

QStringList list(const QString &folder) {
    return QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
}

// Stands in for FFmpeg, which can go on after Player has crashed. It works in the job's folder until a file named stop is there.
int help(const QString &scratch) {
    QFile output("output");
    CHECK(output.open(QFile::WriteOnly) && write(scratch + "/helping", {}));
    for (int i = 0; i < beyondPatience * 100 && !QFile::exists(scratch + "/stop"); ++i) QThread::msleep(10);
    output.close();
    QDir::setCurrent(scratch);
    return write(scratch + "/helped", {}) ? 0 : 1;
}

// A Player with a job in each of these folders. It prints their paths, then crashes, or works until it's stopped.
int work(const QString &mode, const QStringList &patterns, const QString &scratch) {
    std::vector<std::unique_ptr<JobFolder>> jobs;
    for (const auto &pattern : patterns) {
        jobs.push_back(std::make_unique<JobFolder>(pattern));
        CHECK(jobs.back()->isValid() && write(jobs.back()->filePath("output.part"), "half"));
        std::printf("%s\n", jobs.back()->path().toUtf8().constData());
    }
    std::fflush(stdout);
    if (mode == "crash") std::_Exit(0);
    MediaProcess helper;
    if (mode == "help") {
        helper.setWorkingDirectory(jobs.front()->path());
        helper.start(QCoreApplication::applicationFilePath(), {"helper", scratch});
        CHECK(helper.waitForStarted());
    }
    // Longer than all of smoke.sh, which stops it.
    QThread::sleep(3600);
    return 1;
}

// Another folder at this path, as someone could put into a shared temporary folder.
bool link(const QString &target, const QString &path) {
#ifdef Q_OS_WIN
    return QProcess::execute("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(path), QDir::toNativeSeparators(target)}) == 0;
#else
    return QFile::link(target, path);
#endif
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto arguments = app.arguments();
    if (arguments.value(1) == "helper") return help(arguments.at(2));
    if (arguments.size() > 3) {
        JobFolder::notes = arguments.at(2);
        return work(arguments.at(1), arguments.mid(3), QFileInfo(arguments.at(2)).path());
    }

    QTemporaryDir scratch;
    CHECK(scratch.isValid());
    const auto notes = scratch.filePath("notes"), temporary = scratch.filePath("temporary"), clips = scratch.filePath("Clips – 带空格");
    CHECK(QDir().mkpath(temporary) && QDir().mkpath(clips));
    const auto program = app.applicationFilePath(), speech = temporary + "/player-speech-XXXXXX";
    const auto noted = [&] { return list(notes).size(); };
    const auto crash = [&](const QStringList &patterns) {
        QProcess player;
        player.start(program, QStringList{"crash", notes} + patterns);
        return player.waitForFinished() && player.exitCode() == 0 ? QString::fromUtf8(player.readAllStandardOutput()).remove('\r').split('\n', Qt::SkipEmptyParts)
                                                                   : QStringList();
    };
    const auto start = [&](QProcess &player, const QString &mode, const QString &pattern) {
        player.start(program, {mode, notes, pattern});
        return player.waitForReadyRead() ? QString::fromUtf8(player.readLine()).trimmed() : QString();
    };
    const auto stop = [](QProcess &player) {
        player.kill();
        return player.waitForFinished();
    };

    // Programs that don't say where the notes are, such as other tests, never write or read any.
    {
        JobFolder job(speech);
        JobFolder::removeAbandoned();
        CHECK(job.isValid() && !QFileInfo::exists(notes));
    }
    JobFolder::notes = notes;
    // The first start of all has none to read either.
    JobFolder::removeAbandoned();
    CHECK(!QFileInfo::exists(notes) && list(temporary).isEmpty());

    // Each kind of job, and what must never go: a folder of a version that writes no notes, and the viewer's own.
    const auto older = temporary + "/player-speech-aBcDeF", own = clips + "/.player-clip-summer";
    CHECK(QDir().mkpath(older) && write(older + "/audio.pcm", "sound") && QDir().mkpath(own) && write(own + "/Beach.mp4", "clip"));
    const auto left = crash({speech, temporary + "/player-translate-XXXXXX", temporary + "/player-qt-update-XXXXXX",
                             clips + "/.player-qt-update-XXXXXX", clips + "/.player-clip-XXXXXX", clips + "/.player-model-XXXXXX"});
    CHECK(left.size() == 6 && noted() == 6);
    for (const auto &folder : left) CHECK(list(folder) == QStringList{"output.part"});
    // Another Player is still working.
    QProcess other;
    const auto busy = start(other, "work", speech);
    CHECK(QFileInfo(busy).isDir() && noted() == 7);
    // A failed check can name it, with what it was asked to do. Windows promises no order for the list.
    const auto programs = stillRunning();
    const bool named = std::any_of(programs.cbegin(), programs.cend(), [&](const QString &line) {
        return line.startsWith(QString("process %1 has been running for ").arg(other.processId())) && line.contains(" work ");
    });
    if (!named) qCritical().noquote() << programs.join('\n');
    CHECK(named);
    // So is this one.
    auto mine = std::make_unique<JobFolder>(speech);
    CHECK(mine->isValid() && noted() == 8);
    JobFolder::removeAbandoned();
    for (const auto &folder : left) CHECK(!QFileInfo::exists(folder));
    CHECK(QFile::exists(busy + "/output.part") && QFileInfo(mine->path()).isDir() && noted() == 2);
    CHECK(QFile::exists(older + "/audio.pcm") && QFile::exists(own + "/Beach.mp4"));
    // A job that ends takes its note with it.
    mine.reset();
    CHECK(noted() == 1);
    // Ended by force, which works like a crash.
    CHECK(stop(other));
    JobFolder::removeAbandoned();
    CHECK(!QFileInfo::exists(busy) && noted() == 0);

    // A finished clip gets its real name, and the installer keeps its folder.
    {
        JobFolder clip(clips + "/.player-clip-XXXXXX"), update(speech);
        CHECK(QDir().rename(clip.path(), clips + "/Episode clip"));
        clip.setAutoRemove(false);
        CHECK(noted() == 2);
        update.forget();
        CHECK(noted() == 1);
        JobFolder::removeAbandoned();
        CHECK(QFileInfo(update.path()).isDir());
    }
    CHECK(noted() == 0 && QFileInfo(clips + "/Episode clip").isDir());

    // The clip's drive isn't connected, then it is.
    auto clip = crash({clips + "/.player-clip-XXXXXX"}).value(0);
    const auto away = scratch.filePath("away");
    CHECK(QDir().rename(clips, away));
    JobFolder::removeAbandoned();
    CHECK(noted() == 1 && QDir().rename(away, clips) && QFileInfo(clip).isDir());
    JobFolder::removeAbandoned();
    CHECK(noted() == 0 && !QFileInfo::exists(clip) && QFileInfo(clips).isDir());
    // The system or the viewer was faster.
    clip = crash({clips + "/.player-clip-XXXXXX"}).value(0);
    CHECK(QDir(clip).removeRecursively());
    JobFolder::removeAbandoned();
    CHECK(noted() == 0);

    // A link in its place is left alone, and so is what it leads to.
    auto folder = crash({speech}).value(0);
    CHECK(QDir(folder).removeRecursively() && link(own, folder));
    JobFolder::removeAbandoned();
    CHECK(noted() == 0 && QFile::exists(own + "/Beach.mp4") && QFile::exists(folder + "/Beach.mp4"));

    // Something that can't be deleted stays, and the next start tries again.
    folder = crash({speech}).value(0);
    CHECK(QDir().mkpath(folder + "/Mine") && write(folder + "/Mine/Notes.txt", "mine"));
    JobFolder::removeAbandoned();
    CHECK(noted() == 1 && QFile::exists(folder + "/Mine/Notes.txt"));
    CHECK(QDir(folder + "/Mine").removeRecursively());
    JobFolder::removeAbandoned();
    CHECK(noted() == 0 && !QFileInfo::exists(folder));

    // FFmpeg goes on after Player crashed. It doesn't have Player's lock, and only Windows keeps the files it uses.
    QProcess player;
    folder = start(player, "help", speech);
    CHECK(waitUntil([&] { return QFile::exists(scratch.filePath("helping")); }, {}) && stop(player));
    JobFolder::removeAbandoned();
#ifdef Q_OS_WIN
    CHECK(QFile::exists(folder + "/output") && !QFile::exists(folder + "/output.part") && noted() == 1);
#else
    CHECK(!QFileInfo::exists(folder) && noted() == 0);
#endif
    CHECK(!QFile::exists(scratch.filePath("helped")) && write(scratch.filePath("stop"), {}));
    CHECK(waitUntil([&] {
        JobFolder::removeAbandoned();
        return QFile::exists(scratch.filePath("helped")) && !QFileInfo::exists(folder) && noted() == 0;
    }, {}));

    // Notes that another Player hasn't finished yet, or that lead somewhere else, change nothing.
    const auto movies = scratch.filePath("Movies");
    CHECK(QDir().mkpath(movies) && write(movies + "/Film.mkv", "film"));
    const auto unfinished = older.chopped(1).toUtf8();
    for (const auto &text : {QByteArray(), unfinished, movies.toUtf8(), (movies + "/").toUtf8(), QByteArray("player-speech-aBcDeF")})
        CHECK(write(notes + "/" + QString::number(noted()), text));
    CHECK(noted() == 5);
    JobFolder::removeAbandoned();
    CHECK(noted() == 5 && QFile::exists(movies + "/Film.mkv") && QFile::exists(older + "/audio.pcm"));
    CHECK(QDir(notes).removeRecursively());

    // Other copies start at any moment, also while a job is just starting or ending.
    std::atomic<bool> finished = false;
    std::vector<std::thread> starts;
    for (int i = 0; i < 3; ++i) starts.emplace_back([&] { while (!finished) JobFolder::removeAbandoned(); });
    int lost = 0;
    for (int i = 0; i < 500; ++i) {
        JobFolder job(speech), update(speech);
        update.forget();
        if (!write(job.filePath("audio.pcm"), "sound") || !write(update.filePath("Player.zip"), "package")) ++lost;
        std::this_thread::yield();
        if (!QFile::exists(job.filePath("audio.pcm")) || !QFile::exists(update.filePath("Player.zip"))) ++lost;
    }
    finished = true;
    for (auto &start : starts) start.join();
    CHECK(!lost && noted() == 0);
    return 0;
}
