#include "WorkThreads.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (0)

namespace {
using namespace WorkThreads;

// A processor as Linux describes it: one kind of core after the other.
struct Kind { int cores, threads; const char *speed; };
class Files {
public:
    explicit Files(const QList<Kind> &kinds, const char *file = "cpufreq/cpuinfo_max_freq") {
        for (const auto &kind : kinds) for (int i = 0; i < kind.cores; ++i) {
            const auto first = all.size();
            for (int j = 0; j < kind.threads; ++j) {
                const auto cpu = "devices/system/cpu/cpu" + QString::number(all.size()) + '/';
                write(cpu + "topology/thread_siblings_list", QByteArray::number(first) + '-' + QByteArray::number(first + kind.threads - 1));
                if (kind.speed) write(cpu + file, kind.speed);
                all << int(all.size());
            }
        }
    }
    void write(const QString &path, const QByteArray &text) {
        QDir(dir.path()).mkpath(QFileInfo(path).path());
        QFile file(dir.filePath(path));
        if (!file.open(QFile::WriteOnly) || file.write(text + '\n') < 0) qFatal("Couldn't write a file");
    }
    int fast() const { return fast(all); }
    int fast(const QList<int> &allowed) const { return cores(allowed).fast; }
    Cores cores(const QList<int> &allowed) const { return Linux::cores(dir.path(), allowed); }
    double share(const QByteArray &membership) const { return Linux::share(dir.path(), membership); }
    QList<int> all;
private:
    QTemporaryDir dir;
};
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto threads = [](int fastCores, int processors, double share = 0) { return choose({{fastCores}, processors, share}, 4); };
    // One for each fast core.
    CHECK(threads(8, 16) == 8 && threads(6, 12) == 6 && threads(6, 22) == 6 && threads(8, 24) == 8);
    // Where every core is equal and has one thread, four processors stay free for a video.
    CHECK(threads(12, 12) == 8 && threads(10, 10) == 6 && threads(8, 8) == 4 && threads(5, 10) == 5);
    // More threads than before never leave fewer than four free, whatever the system reports.
    for (int cores = 0; cores <= 130; ++cores) for (int processors = 1; processors <= 130; ++processors) {
        const int chosen = threads(cores, processors);
        CHECK(chosen >= 4 && chosen <= most && (chosen == 4 || (processors - chosen >= 4 && chosen <= cores)));
    }
    // Never fewer than before, whatever that was, also when nobody knows the cores.
    CHECK(threads(6, 6) == 4 && threads(4, 8) == 4 && threads(2, 12) == 4 && threads(2, 2) == 4 && threads(0, 16) == 4);
    CHECK(choose({{2}, 2}, 2) == 2 && choose({{1}, 1}, 1) == 1);
    CHECK(threads(64, 128) == most);
    // A limit on the time counts like fewer processors.
    CHECK(threads(16, 32, 12.5) == 8 && threads(16, 32, 8.5) == 4 && threads(16, 32, 1) == 4 && threads(16, 32, 100) == 16);

    CHECK((Linux::numbers("0-3,8,10-11") == QList<int>{0, 1, 2, 3, 8, 10, 11}) && Linux::numbers("").isEmpty() && Linux::numbers("x-3").isEmpty());
    // Two threads on a core count once.
    CHECK(Files({{8, 2, "5000000"}}).fast() == 8);
    // The best cores of a processor are a little faster, but not another kind.
    CHECK(Files({{2, 2, "6000000"}, {6, 2, "5600000"}}).fast() == 8);
    CHECK(Files({{4, 2, "5100000"}, {8, 2, "3300000"}}).fast() == 4);
    CHECK(Files({{4, 1, "1024"}, {4, 1, "530"}}, "cpu_capacity").fast() == 4);
    // Efficiency cores with nearly the same clock are known by their list.
    Files hybrid({{6, 1, "5200000"}, {8, 1, "4600000"}});
    CHECK(hybrid.fast() == 14);
    hybrid.write("devices/cpu_atom/cpus", "6-13");
    CHECK(hybrid.fast() == 6);
    // Only the processors this process may use count, also when no fast one is among them.
    CHECK(hybrid.fast({0, 1, 6, 7}) == 2 && hybrid.fast({6, 7, 8, 9, 10}) == 5 && hybrid.fast({}) == 0);
    // Two threads on each fast core, one on the others, and a third kind that's slower still.
    Files three({{6, 2, "5100000"}, {8, 1, "3800000"}, {2, 1, "2500000"}});
    CHECK(three.fast() == 6 && three.cores(three.all).slower == 10 && three.all.size() == 22);
    three.write("devices/cpu_atom/cpus", "12-21");
    CHECK(three.fast() == 6);
    // A virtual machine says nothing about speeds, and some say nothing at all.
    CHECK(Files({{8, 1, nullptr}}).fast() == 8 && Files({}).fast({0, 1, 2, 3, 4, 5}) == 6);

    Files limited({});
    CHECK(limited.share("0::/app.slice/player.scope\n") == 0);
    limited.write("fs/cgroup/app.slice/player.scope/cpu.max", "max 100000");
    CHECK(limited.share("0::/app.slice/player.scope\n") == 0);
    limited.write("fs/cgroup/app.slice/cpu.max", "650000 100000");
    CHECK(limited.share("0::/app.slice/player.scope\n") == 6.5);
    limited.write("fs/cgroup/cpu.max", "200000 100000");
    CHECK(limited.share("0::/app.slice/player.scope\n") == 2 && limited.share("0::/\n") == 2);
    CHECK(limited.share("4:cpu:/app.slice\n") == 0 && limited.share("") == 0);

    // What a bug report says.
    CHECK(describe({{6, 10}, 22}, 4) == "CPU threads: 6 (cores: 6 fast, 10 slower; logical processors: 22)");
    CHECK(describe({{8}, 16}, 4) == "CPU threads: 8 (cores: 8, all equally fast; logical processors: 16)");
    CHECK(describe({{16}, 32, 6.5}, 4) == "CPU threads: 4 (cores: 16, all equally fast; logical processors: 32; limited to the time of 6.5)");
    CHECK(describe({{}, 12}, 4) == "CPU threads: 4 (logical processors: 12)");

    // This computer. The log shows what the systems the tests run on report.
    const auto computer = find();
    const auto described = describe(4);
    qInfo("%s", described.c_str());
    CHECK(computer.processors >= 1 && computer.cores.fast >= 0 && computer.cores.fast + computer.cores.slower <= computer.processors);
    CHECK(choose(computer, 4) >= 4 && choose(computer, 4) <= most);
    CHECK(described.find("CPU threads: " + std::to_string(choose(computer, 4)) + " (") == 0);
#ifdef Q_OS_MACOS
    CHECK(choose(computer, 4) == 4);
#else
    CHECK(computer.cores.fast > 0);
#endif
    return 0;
}
