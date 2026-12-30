#pragma once
// For tests of what Player does while a program takes its time to end, as on a drive that no longer answers.
#include "MediaProcess.h"
#include <QCoreApplication>
#include <QList>
#include <QThread>
#include <algorithm>
#include <utility>

namespace {
// Takes MediaProcess's place in the code that a test includes after this. A program that Player kills doesn't end
// until the test lets it. No real program can do that on every system, so this holds back the kill.
class SlowProcess : public MediaProcess {
public:
    using MediaProcess::MediaProcess;
    ~SlowProcess() override {
        // MediaProcess would now wait up to 30 seconds for it.
        if (state() != QProcess::NotRunning) ++awaited;
        started.removeOne(this);
        killed.removeOne(this);
    }
    template<typename... Mode>
    void start(const QString &program, const QStringList &arguments, Mode... mode) {
        // One that reads a stuck file never ends by itself.
        const bool stuck = program == stuckProgram && arguments.join(' ').contains("Stuck");
        if (stuck && state() == QProcess::NotRunning) started.append(this);
        MediaProcess::start(stuck ? QCoreApplication::applicationFilePath() : program, stuck ? QStringList{"stuck"} : arguments, mode...);
    }
    void kill() {
        if (!holding) MediaProcess::kill();
        else if (state() != QProcess::NotRunning && !killed.contains(this)) killed.append(this);
    }
    bool waitForFinished(int msecs = 30000) {
        // Player would stand still for as long as the program likes. This one ends then, so that the test doesn't hang.
        if ((msecs < 0 || msecs > 1000) && killed.removeOne(this)) {
            ++awaited;
            MediaProcess::kill();
        }
        return MediaProcess::waitForFinished(msecs);
    }
    static void letKilledEnd() {
        for (auto *process : std::exchange(killed, {})) process->MediaProcess::kill();
    }
    // Stuck programs that still run.
    static qsizetype stuck() {
        return std::count_if(started.cbegin(), started.cend(), [](const auto *process) { return process->state() == QProcess::Running; });
    }
    static inline QString stuckProgram = "ffmpeg";
    static inline QList<SlowProcess *> started, killed;
    static inline int awaited = 0;
    static inline bool holding = true;
};

// What a stuck program does. Longer than the whole test, which ends it.
int beStuck() {
    QThread::sleep(1800);
    return 0;
}
}
