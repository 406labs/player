#include "ClipWatch.h"
#include <QProcess>
#if defined(Q_OS_MACOS)
#include <libproc.h>
#include <vector>
#elif defined(Q_OS_WIN)
#include <qt_windows.h>
#elif defined(Q_OS_LINUX)
#include <QFile>
#endif

namespace {
// A number that changes when the process reads from a file.
quint64 readPosition(qint64 pid) {
    quint64 total = 0;
#if defined(Q_OS_MACOS)
    // The system's own counters leave out network drives, so add up where it is in each open file.
    const int size = proc_pidinfo(int(pid), PROC_PIDLISTFDS, 0, nullptr, 0);
    if (size <= 0) return 0;
    std::vector<proc_fdinfo> files(size_t(size) / sizeof(proc_fdinfo));
    const int used = proc_pidinfo(int(pid), PROC_PIDLISTFDS, 0, files.data(), int(files.size() * sizeof(proc_fdinfo)));
    for (int i = 0; i < used / int(sizeof(proc_fdinfo)); ++i) {
        vnode_fdinfo file{};
        if (files[size_t(i)].proc_fdtype == PROX_FDTYPE_VNODE &&
            proc_pidfdinfo(int(pid), files[size_t(i)].proc_fd, PROC_PIDFDVNODEINFO, &file, sizeof(file)) == sizeof(file))
            total += quint64(file.pfi.fi_offset);
    }
#elif defined(Q_OS_WIN)
    if (const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid))) {
        IO_COUNTERS counters{};
        if (GetProcessIoCounters(handle, &counters)) total = counters.ReadTransferCount;
        CloseHandle(handle);
    }
#elif defined(Q_OS_LINUX)
    QFile file(QString("/proc/%1/io").arg(pid));
    if (file.open(QFile::ReadOnly))
        for (const auto &line : file.readAll().split('\n'))
            if (line.startsWith("rchar:")) total = line.mid(6).trimmed().toULongLong();
#endif
    return total;
}
}

ClipWatch::ClipWatch(const QProcess &process, int interval, int limit) : process(process), limit(limit) {
    timer.setInterval(interval);
    connect(&timer, &QTimer::timeout, this, &ClipWatch::check);
}

void ClipWatch::start() {
    idle = 0;
    moved = false;
    position = 0;
    values.clear();
    timer.start();
}

void ClipWatch::progress(const QByteArray &line) {
    const auto at = line.indexOf('=');
    const auto key = line.left(at);
    // The others, such as the speed, change on their own.
    if (key != "frame" && key != "total_size" && key != "out_time_us") return;
    auto &value = values[key];
    if (value != line) moved = true;
    value = line;
}

void ClipWatch::check() {
    const auto now = readPosition(process.processId());
    idle = moved || now != position ? 0 : idle + 1;
    moved = false;
    position = now;
    if (idle < limit) return;
    timer.stop();
    emit stuck();
}
