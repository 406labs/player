#pragma once
#include <QByteArray>
#include <QStringList>
#include <functional>

// QProcess forks Player. That holds up every thread that allocates memory until the fork is done,
// including mpv's audio callback, which then misses its deadline and drops a moment of sound.
// posix_spawn starts the program without copying Player's memory map, so the sound carries on.
namespace SpawnedProcess {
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
