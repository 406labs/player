// What happens to a video when FFprobe or FFmpeg fails while measuring it.
#include "MediaProcess.h"
#include "TestWait.h"
#include <QHash>
#include <QSemaphore>
#include <QTemporaryDir>
#include <atomic>
#include <cstdio>
#include <memory>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); qCritical() << "Started:" << StandIn::started; return 1; } } while (false)

namespace {
// Takes MediaProcess's place in Loudness. Its programs are this test itself, which answers as FFprobe and FFmpeg do.
class StandIn : public MediaProcess {
public:
    using MediaProcess::MediaProcess;
    template<typename... Mode>
    void start(const QString &program, const QStringList &arguments, Mode... mode) {
        const auto input = arguments.indexOf("-i");
        const auto file = input < 0 ? arguments.last() : arguments.at(input + 1);
        const auto run = program + ' ' + QFileInfo(file).completeBaseName();
        started << run;
        times << clock.elapsed();
        const auto way = ways[run].isEmpty() ? QString("work") : ways[run].takeFirst();
        if (way == "change") {
            QFile media(file);
            if (!media.open(QIODevice::Append) || media.write("x") != 1) qCritical("Can't change the file");
        }
        MediaProcess::start(way == "absent" ? QCoreApplication::applicationDirPath() + "/absent" : QCoreApplication::applicationFilePath(),
                            {way == "fail" || way == "hang" ? way : program, run}, mode...);
    }
    // What the next runs of a program do with a file. After those, they work.
    static inline QHash<QString, QStringList> ways;
    static inline QStringList started;
    static inline QList<qint64> times;
    static inline QElapsedTimer clock;
};

int beProgram(const QByteArray &role, const QByteArray &run) {
    if (role == "fail") return 1;
    if (role == "hang") QThread::sleep(beyondPatience);
    if (role == "ffprobe") std::fputs(run.endsWith("Mute") ? "0,video,0\n" : "0,video,0\n1,audio,0\n", stdout);
    if (role == "ffmpeg") std::fputs("[Parsed_ebur128_0 @ 0x1] Summary:\n\n  Integrated loudness:\n    I:         -30.0 LUFS\n", stderr);
    return 0;
}
}

#define MediaProcess StandIn
#include "Loudness.cpp"

namespace {
// The gain for the level that the stand-in reports.
constexpr double gain = 7;

QString folder;
QString media(const char *name) {
    const auto path = folder + '/' + name + ".mkv";
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(name) <= 0) qCritical("Can't write a file");
    return path;
}

// A video that plays, with the next one if there is one.
struct Scene {
    explicit Scene(const QHash<QString, QStringList> &ways, const char *playing = "First", const char *following = nullptr, bool measured = false)
        : first(media(playing)), next(following ? media(following) : QString()) {
        QSettings().remove("loudness");
        StandIn::ways = ways;
        StandIn::started.clear();
        StandIn::times.clear();
        if (measured) LoudnessScan::store(*LoudnessScan::snapshot(first), {{1, -30}});
        loudness = std::make_unique<Loudness>([this](double dB, bool) { steps << dB; return true; });
        loudness->setEnabled(true);
        open(first);
        loudness->setNext(next);
    }
    double open(const QString &path) {
        const double starting = loudness->opened(path, true, 1, LoudnessScan::snapshot(path));
        loudness->started();
        return starting;
    }
    // Does something each time the playing video's run has failed, and so during the pause after it.
    void inPause(std::function<void()> action) {
        QObject::connect(loudness.get(), &Loudness::changed, &context, [this, action] {
            if (loudness && loudness->measuring().isEmpty() && !StandIn::started.isEmpty()) action();
        }, Qt::QueuedConnection);
    }
    bool until(const std::function<bool()> &condition) { return waitUntil(condition, {loudness.get()}); }
    bool measures(const QString &path) { return until([&] { return LoudnessScan::stored(path) && loudness->measuring().isEmpty(); }); }
    const QString first, next;
    QList<double> steps;
    std::unique_ptr<Loudness> loudness;
    QObject context;
};

// Long enough for every retry there could be.
void letPausesPass() {
    QElapsedTimer passed;
    passed.start();
    waitUntil([&] { return passed.elapsed() > 6 * Loudness::retryPause; }, {});
}

// Fails once, then works.
int failsOnce(const QString &program, const QString &way) {
    const auto runs = [&](const QString &file) {
        const QStringList whole{"ffprobe " + file, "ffmpeg " + file};
        return whole.first(program == "ffprobe" ? 1 : 2) + whole;
    };
    {
        // The playing video stays open, and moves to its level step by step.
        Scene scene({{program + " First", {way}}});
        CHECK(scene.measures(scene.first) && StandIn::started == runs("First"));
        const int again = program == "ffprobe" ? 1 : 2;
        CHECK(StandIn::times.at(again) - StandIn::times.at(again - 1) >= Loudness::retryPause);
        CHECK(scene.loudness->property("target").toDouble() == gain);
        CHECK(scene.until([&] { return !scene.steps.isEmpty(); }) && scene.steps.first() > 0 && scene.steps.first() < 1);
    }
    {
        // The next one then starts at its level.
        Scene scene({{program + " Next", {way}}}, "First", "Next", true);
        CHECK(scene.measures(scene.next) && StandIn::started == runs("Next"));
        scene.loudness->leaving(scene.next);
        CHECK(scene.open(scene.next) == gain);
    }
    return 0;
}

int run() {
    for (const char *program : {"ffprobe", "ffmpeg"})
        for (const char *way : {"fail", "absent"})
            if (failsOnce(program, way)) return 1;
    {
        // The next video has its turn during the pause. The playing one doesn't wait until that run ends.
        Scene scene({{"ffprobe First", {"fail"}}, {"ffprobe Next", {"hang"}}}, "First", "Next");
        CHECK(scene.measures(scene.next) && LoudnessScan::stored(scene.first));
        CHECK(StandIn::started == QStringList({"ffprobe First", "ffprobe Next", "ffprobe First", "ffmpeg First", "ffprobe Next", "ffmpeg Next"}));
    }
    {
        // One that always fails is given up, and doesn't keep the next one from its level.
        Scene scene({{"ffprobe First", QStringList(9, "fail")}}, "First", "Next");
        const auto tries = [] { return StandIn::started.count("ffprobe First"); };
        CHECK(scene.until([&] { return tries() == 1 + Loudness::retries; }) && scene.measures(scene.next));
        letPausesPass();
        CHECK(tries() == 1 + Loudness::retries && !LoudnessScan::stored(scene.first));
        // Opening it again starts afresh.
        StandIn::ways = {{"ffprobe First", {"fail"}}};
        scene.loudness->leaving(scene.first);
        scene.open(scene.first);
        CHECK(scene.measures(scene.first));
    }
    {
        // A video without sound has nothing to measure.
        Scene scene({}, "Mute", "Next");
        CHECK(scene.measures(scene.next));
        letPausesPass();
        CHECK(StandIn::started == QStringList({"ffprobe Mute", "ffprobe Next", "ffmpeg Next"}));
    }
    {
        // A run that takes too long would do so again.
        const int usual = std::exchange(Loudness::timeLimit, 50);
        Scene scene({{"ffprobe First", {"hang"}}});
        Loudness::timeLimit = usual;
        CHECK(scene.until([&] { return StandIn::started.size() == 1 && scene.loudness->measuring().isEmpty(); }));
        letPausesPass();
        CHECK(StandIn::started.size() == 1);
    }
    {
        // So would one of a file that keeps changing.
        Scene scene({{"ffmpeg First", {"change"}}});
        CHECK(scene.until([&] { return StandIn::started.size() == 2 && scene.loudness->measuring().isEmpty(); }));
        letPausesPass();
        CHECK(StandIn::started.size() == 2 && !LoudnessScan::stored(scene.first));
    }
    {
        // Player returns to History.
        Scene scene({{"ffprobe First", {"fail"}}});
        bool paused = false;
        scene.inPause([&] { if (!std::exchange(paused, true)) scene.loudness->closed(); });
        CHECK(scene.until([&] { return paused; }));
        letPausesPass();
        CHECK(StandIn::started.size() == 1 && !LoudnessScan::stored(scene.first));
    }
    {
        // The setting is switched off, and later on again.
        Scene scene({{"ffprobe First", {"fail"}}});
        bool paused = false;
        scene.inPause([&] { if (!std::exchange(paused, true)) scene.loudness->setEnabled(false); });
        CHECK(scene.until([&] { return paused; }));
        letPausesPass();
        CHECK(StandIn::started.size() == 1);
        scene.loudness->setEnabled(true);
        CHECK(scene.measures(scene.first));
    }
    {
        // The file is deleted. No program starts for it.
        Scene scene({{"ffprobe First", {"fail"}}});
        bool deleted = false;
        scene.inPause([&] { deleted |= QFile::remove(scene.first); });
        CHECK(scene.until([&] { return deleted; }));
        letPausesPass();
        CHECK(StandIn::started.size() == 1 && scene.loudness->measuring().isEmpty());
    }
    {
        // The file is gone at the second try and back at the third, as with a drive that was away.
        Scene scene({{"ffprobe First", {"fail"}}});
        const auto away = folder + "/Away.mkv";
        int pauses = 0;
        scene.inPause([&] {
            if (++pauses == 1) QFile::rename(scene.first, away);
            else if (pauses == 2) QFile::rename(away, scene.first);
        });
        CHECK(scene.measures(scene.first) && pauses >= 2);
        CHECK(StandIn::started == QStringList({"ffprobe First", "ffprobe First", "ffmpeg First"}));
    }
    {
        // The drive doesn't answer when the pause is over. No program starts until it does.
        Scene scene({{"ffprobe First", {"fail"}}});
        std::atomic_int asked = 0;
        QSemaphore answer;
        bool paused = false;
        scene.inPause([&] {
            if (!std::exchange(paused, true)) DriveQuestion::asking = [&] { ++asked; answer.acquire(); };
        });
        const bool silent = scene.until([&] { return asked == 1; });
        letPausesPass();
        const bool waited = asked == 1 && StandIn::started.size() == 1;
        answer.release(100);
        CHECK(silent && waited && scene.measures(scene.first));
        DriveQuestion::asking = {};
    }
    {
        // Player quits.
        Scene scene({{"ffprobe First", {"fail"}}});
        scene.inPause([&] { scene.loudness.reset(); });
        CHECK(waitUntil([&] { return !scene.loudness; }, {}));
        letPausesPass();
        CHECK(StandIn::started.size() == 1);
    }
    return 0;
}
}

int main(int argc, char **argv) {
    if (argc > 2) return beProgram(argv[1], argv[2]);
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    folder = directory.path();
    app.setOrganizationName("PlayerLoudnessRetryTests");
    app.setApplicationName("Temporary");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder);
    StandIn::clock.start();
    Loudness::settlePause = 0;
    Loudness::retryPause = 50;
    return run();
}
#include "moc_Loudness.cpp"
