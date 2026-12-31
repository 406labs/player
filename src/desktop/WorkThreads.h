#pragma once
#include <QByteArray>
#include <QFile>
#include <QList>
#include <QMap>
#include <QString>
#include <QThread>
#include <algorithm>
#include <string>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <vector>
#elif defined(Q_OS_LINUX)
#include <cerrno>
#include <sched.h>
#endif

// How many threads the speech and translation engines get on the main processor. Their threads
// wait for each other after every step. A slow core, or a second thread on the same core, then
// adds little and can hold the fast ones up, so it's one thread for each fast core.
namespace WorkThreads {
// A video that plays meanwhile needs about two processors. But with fewer than four free it dropped
// frames in tests, even though the job had a low priority.
constexpr int spare = 4, most = 16;

struct Cores { int fast = 0, slower = 0; }; // Without fast ones, nobody knows the cores.

// What this process may use. A processor is what the system runs a thread on, and a core can have two.
struct Computer {
    Cores cores;
    int processors = 1;
    double share = 0; // How many processors' worth of time there is, or 0 for all of it.
};

// Never fewer than what a job had on every computer before this.
inline int choose(const Computer &computer, int before) {
    const int processors = computer.share > 0 ? std::min(computer.processors, int(computer.share)) : computer.processors;
    return std::max(before, std::min({computer.cores.fast, processors - spare, most}));
}

// Linux describes the processor in files. Tests bring their own.
namespace Linux {
inline QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QFile::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

// "0-3,8" as numbers.
inline QList<int> numbers(const QByteArray &list) {
    QList<int> result;
    for (const auto &range : list.split(',')) {
        const auto ends = range.split('-');
        bool first = false, last = false;
        const int from = ends.first().toInt(&first), to = ends.last().toInt(&last);
        if (first && last) for (int i = from; i <= to && result.size() < 65536; ++i) result << i;
    }
    return result;
}

inline Cores cores(const QString &system, const QList<int> &allowed) {
    // Intel's efficiency cores can reach nearly the same clock as the others, so their list goes first.
    const auto efficient = numbers(read(system + "/devices/cpu_atom/cpus"));
    QMap<int, double> speeds;
    for (const int cpu : allowed) {
        const auto folder = system + "/devices/system/cpu/cpu" + QString::number(cpu);
        const auto threads = numbers(read(folder + "/topology/thread_siblings_list"));
        auto speed = read(folder + "/cpu_capacity").toDouble();
        if (speed <= 0) speed = read(folder + "/cpufreq/cpuinfo_max_freq").toDouble();
        speeds[threads.isEmpty() ? cpu : threads.first()] = efficient.contains(cpu) ? 0 : std::max(speed, 1.);
    }
    double top = 0;
    for (const auto speed : std::as_const(speeds)) top = std::max(top, speed);
    // Cores of the same kind differ by a few percent.
    const int fast = int(std::count_if(speeds.cbegin(), speeds.cend(), [&](double speed) { return speed >= .85 * top; }));
    return {fast, int(speeds.size()) - fast};
}

// How many processors' worth of time the group and those around it may use. 0 without a limit.
inline double share(const QString &system, const QByteArray &membership) {
    double least = 0;
    for (const auto &line : membership.split('\n')) {
        if (!line.startsWith("0::/")) continue;
        for (auto path = QString::fromUtf8(line.mid(3)); ; path.truncate(path.lastIndexOf('/'))) {
            const auto limit = read(system + "/fs/cgroup" + path + "/cpu.max").split(' ');
            const double quota = limit.first().toDouble(), period = limit.last().toDouble();
            if (quota > 0 && period > 0) least = least > 0 ? std::min(least, quota / period) : quota / period;
            if (path.isEmpty()) break;
        }
    }
    return least;
}
}

inline Computer find() {
    Computer computer;
    computer.processors = std::max(1, QThread::idealThreadCount());
#ifdef Q_OS_WIN
    // The cores in this thread's processor group, which has up to 64 processors. That's enough for the most threads.
    GROUP_AFFINITY here{};
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    std::vector<char> data(size);
    if (!size || !GetThreadGroupAffinity(GetCurrentThread(), &here) ||
        !GetLogicalProcessorInformationEx(RelationProcessorCore,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(data.data()), &size)) return computer;
    int fastest = -1;
    for (DWORD at = 0; at < size;) {
        const auto *core = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(data.data() + at);
        const auto &own = core->Processor.GroupMask[0];
        const int kind = core->Processor.EfficiencyClass; // Higher is faster.
        if (own.Group == here.Group && (own.Mask & here.Mask)) {
            auto &cores = computer.cores;
            if (kind > fastest) {
                cores = {0, cores.fast + cores.slower};
                fastest = kind;
            }
            ++(kind == fastest ? cores.fast : cores.slower);
        }
        at += core->Size;
    }
#elif defined(Q_OS_LINUX)
    QList<int> allowed;
    // The kernel refuses a set that's smaller than its own.
    for (int room = CPU_SETSIZE; room <= 65536; room *= 2) {
        auto *set = CPU_ALLOC(room);
        if (!set) break;
        const auto size = CPU_ALLOC_SIZE(room);
        const bool known = sched_getaffinity(0, size, set) == 0;
        const bool small = !known && errno == EINVAL;
        if (known) for (int cpu = 0; cpu < room; ++cpu) if (CPU_ISSET_S(cpu, size, set)) allowed << cpu;
        CPU_FREE(set);
        if (!small) break;
    }
    computer.cores = Linux::cores("/sys", allowed);
    computer.share = Linux::share("/sys", Linux::read("/proc/self/cgroup"));
#endif
    // Macs have a graphics processor for this, so nothing changes there.
    return computer;
}

// For --version. In a bug report this is the only way to see what the rule found and chose:
// "CPU threads: 6 (cores: 6 fast, 10 slower; logical processors: 22)". Windows' Task Manager uses
// the same words, so the numbers can be compared.
inline std::string describe(const Computer &computer, int before) {
    const auto &cores = computer.cores;
    auto text = "CPU threads: " + std::to_string(choose(computer, before)) + " (";
    if (cores.slower > 0) text += "cores: " + std::to_string(cores.fast) + " fast, " + std::to_string(cores.slower) + " slower; ";
    else if (cores.fast > 0) text += "cores: " + std::to_string(cores.fast) + ", all equally fast; ";
    text += "logical processors: " + std::to_string(computer.processors);
    if (computer.share > 0) text += "; limited to the time of " + QByteArray::number(computer.share, 'g', 3).toStdString();
    return text + ')';
}
inline std::string describe(int before) { return describe(find(), before); }
}
