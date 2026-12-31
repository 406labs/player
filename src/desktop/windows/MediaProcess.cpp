#include "MediaProcess.h"
#include <QAbstractEventDispatcher>
#include <QDeadlineTimer>
#include <algorithm>
#include <qt_windows.h>

namespace {
constexpr int interval = 500;
// Most programs are gone within milliseconds. Nothing gets lost if a slow one is ended.
constexpr int grace = 1000;
}

MediaProcess::MediaProcess(QObject *parent) : QProcess(parent), look(this) {
    look.setInterval(interval);
    connect(&look, &QTimer::timeout, this, &MediaProcess::endIfOver);
    connect(this, &QProcess::stateChanged, this, [this](QProcess::ProcessState now) {
        over.invalidate();
        if (now == QProcess::NotRunning) look.stop();
        else if (now == QProcess::Running && QAbstractEventDispatcher::instance()) look.start();
    });
}

MediaProcess::~MediaProcess() {
    // QProcess's destructor ends a program that still runs and reports that, but the timer is gone by then.
    disconnect(this, &QProcess::stateChanged, this, nullptr);
}

void MediaProcess::endIfOver() {
    if (state() != QProcess::Running) return;
    const HANDLE program = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, DWORD(processId()));
    if (!program) return;
    DWORD code = STILL_ACTIVE;
    if (GetExitCodeProcess(program, &code) && code != STILL_ACTIVE) {
        if (!over.isValid()) over.start();
        else if (over.hasExpired(grace)) TerminateProcess(program, code);
    }
    CloseHandle(program);
}

bool MediaProcess::waitForFinished(int msecs) {
    const QDeadlineTimer limit(msecs);
    for (;;) {
        const auto left = limit.remainingTime();
        if (QProcess::waitForFinished(left < 0 ? interval : int(std::min<qint64>(left, interval)))) return true;
        if (state() == QProcess::NotRunning) return false;
        endIfOver();
        if (limit.hasExpired()) return false;
    }
}
