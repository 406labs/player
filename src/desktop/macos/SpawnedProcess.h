#pragma once
#include <QByteArray>
#include <QStringList>
#include <functional>
#include <sys/types.h>

// QProcess forks Player. That holds up every thread that allocates memory until the fork is done,
// including mpv's audio callback, which then misses its deadline and drops a moment of sound.
// posix_spawn starts the program without copying Player's memory map, so the sound carries on.
namespace SpawnedProcess {
// Starts a program with its output and errors going to these files, or nowhere for -1. Input is
// empty unless it has a file too, and the folder is Player's own unless it's given. The program gets
// none of Player's other files, and no signals that Player blocks or ignores. With a session of its
// own, it can stay when Player quits. Returns -1 if it can't start.
pid_t start(const QString &program, const QStringList &arguments, int output, int errors, int input = -1,
            const QString &folder = {}, bool ownSession = false);

struct Result {
    // The program ran, exited by itself in time and returned 0.
    bool ok = false;
    // What it wrote to standard error, also when it failed or was stopped.
    QByteArray error;
};
// Blocks, so call it from a worker thread. The time limit is asked for again while the program
// runs and may shrink. A program that outlasts it is killed. It gets no input, and its standard
// output is dropped.
Result run(const QString &program, const QStringList &arguments, const std::function<qint64()> &limitMs);
}
