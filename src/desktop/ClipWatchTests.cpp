#include "ClipWatch.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

namespace {
constexpr int childSeconds = 3;

// Stands in for FFmpeg.
int child(const QString &mode, const QString &path) {
    QFile file(path);
    if (!file.open(QFile::ReadOnly | QFile::Unbuffered)) return 2;
    QElapsedTimer time;
    time.start();
    for (int i = 0; time.elapsed() < childSeconds * 1000; ++i) {
        if (mode == "read" && file.read(100).size() != 100) return 3;
        // What FFmpeg prints when it is stuck. Its speed keeps falling.
        std::printf("frame=%d\nspeed=%d\ntotal_size=44\nout_time_us=%d\nprogress=continue\n", mode == "encode" ? i : 7, i, 960000);
        std::fflush(stdout);
        if (mode == "spin") while (time.elapsed() < (i + 1) * 50) {}
        else QThread::msleep(50);
    }
    return 0;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 3) return child(args[1], args[2]);
    QTemporaryDir dir;
    QFile file(dir.filePath("source"));
    if (!file.open(QFile::WriteOnly) || file.write(QByteArray(100000, 'x')) != 100000) qFatal("No source file");
    file.close();
    for (const QString mode : {"read", "encode", "wait", "spin"}) {
        QProcess process;
        // A second without a change, against a child that does something every 50 ms.
        ClipWatch watch(process, 100, 10);
        bool stuck = false;
        QEventLoop loop;
        QObject::connect(&process, &QProcess::readyReadStandardOutput, &loop, [&] {
            while (process.canReadLine()) watch.progress(process.readLine());
        });
        QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&watch, &ClipWatch::stuck, &loop, [&] {
            stuck = true;
            process.kill();
        });
        process.start(app.applicationFilePath(), {mode, file.fileName()});
        watch.start();
        loop.exec();
        watch.stop();
        const bool expected = mode == "wait" || mode == "spin";
        if (stuck != expected) qFatal("%s: %s", qPrintable(mode), stuck ? "stopped while it was working" : "not noticed");
        if (!stuck && process.exitCode() != 0) qFatal("%s: child failed", qPrintable(mode));
    }
}
