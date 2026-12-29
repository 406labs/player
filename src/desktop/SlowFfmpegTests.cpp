// What happens to the next file when FFmpeg takes its time to end, as on a drive that no longer answers.
#include "MediaProcess.h"
#include "TestWait.h"
#include <QImage>
#include <QTemporaryDir>
#include <cstring>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (false)

namespace {
// Takes MediaProcess's place in the code below. A program that Player kills doesn't end until the test lets it.
// No real program can do that on every system, so this holds back the kill.
class SlowProcess : public MediaProcess {
public:
    using MediaProcess::MediaProcess;
    ~SlowProcess() override {
        // MediaProcess would now wait up to 30 seconds for it.
        if (state() != QProcess::NotRunning) ++awaited;
        started.removeOne(this);
        killed.removeOne(this);
    }
    void start(const QString &program, const QStringList &arguments) {
        // One that reads a stuck file never ends by itself.
        const bool stuck = program == stuckProgram && arguments.join(' ').contains("Stuck");
        if (stuck && state() == QProcess::NotRunning) started.append(this);
        MediaProcess::start(stuck ? QCoreApplication::applicationFilePath() : program, stuck ? QStringList{"stuck"} : arguments);
    }
    void kill() {
        if (state() != QProcess::NotRunning && !killed.contains(this)) killed.append(this);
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
};
}

#define MediaProcess SlowProcess
#include "MediaArtwork.h"
#include "Loudness.cpp"

namespace {
bool ffmpeg(const QStringList &arguments) {
    return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + arguments) == 0;
}

// Opens the next file while a program is stuck on the first. The stuck one ends while the next file is
// measured, or not at all.
bool measuresNext(const QString &first, const QString &next, const QString &program, bool ends) {
    QSettings().remove("loudness");
    SlowProcess::stuckProgram = program;
    Loudness loudness([](double, bool) { return true; });
    loudness.setEnabled(true);
    loudness.opened(first, true, 1);
    loudness.started();
    const auto before = SlowProcess::stuck();
    if (!waitUntil([&] { return SlowProcess::stuck() > before; }, {&loudness})) return false;
    QObject::connect(&loudness, &Loudness::changed, &loudness, [&] {
        if (ends && loudness.measuring() == next) SlowProcess::letKilledEnd();
    });
    loudness.leaving(next);
    loudness.opened(next, true, 1);
    loudness.started();
    // Player gives a file up once it's no longer measured and has no level.
    bool tried = false;
    return waitUntil([&] {
        tried |= loudness.measuring() == next;
        return LoudnessScan::stored(next) || (tried && loudness.measuring().isEmpty());
    }, {&loudness}) && LoudnessScan::stored(next) && !LoudnessScan::stored(first);
}

const QStringList red{"-nostdin", "-v", "error", "-f", "lavfi", "-i", "color=red:size=64x36", "-frames:v", "1",
                      "-f", "image2pipe", "-c:v", "mjpeg", "pipe:1"};
bool isRed(const QImage &image) {
    return image.size() == QSize(64, 36) && qRed(image.pixel(32, 18)) > 200 && qGreen(image.pixel(32, 18)) < 50;
}

bool showsNext(bool ends) {
    SlowProcess::stuckProgram = "ffmpeg";
    int shown = 0;
    MediaArtwork artwork([&] { ++shown; });
    const auto before = SlowProcess::stuck();
    artwork.request("Stuck.mkv", {"Stuck.mkv"});
    if (!waitUntil([&] { return SlowProcess::stuck() > before; }, {&artwork})) return false;
    artwork.request("Next.mkv", red);
    if (ends) SlowProcess::letKilledEnd();
    return waitUntil([&] { return shown > 0; }, {&artwork}) && shown == 1 && isRed(artwork.image());
}

// Opens many files on a drive that no longer answers, then one that can be read.
int manyFiles() {
    const auto allEnded = [] { return MediaExtraction::ending.isEmpty() && !SlowProcess::stuck(); };
    SlowProcess::letKilledEnd();
    CHECK(waitUntil(allEnded, {}));
    int shown = 0;
    MediaArtwork artwork([&] { ++shown; });
    for (int i = 0; i < 30; ++i) {
        artwork.request(QString("Stuck %1.mkv").arg(i), {"Stuck.mkv"});
        QCoreApplication::processEvents();
    }
    CHECK(SlowProcess::stuck() == MediaExtraction::mostEnding);
    // It waits until an old one has ended, and isn't lost.
    artwork.request("Next.mkv", red);
    CHECK(artwork.image().isNull());
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([&] { return shown > 0; }, {&artwork}) && shown == 1 && isRed(artwork.image()));
    CHECK(waitUntil(allEnded, {}));
    return 0;
}

// A program that is over its time limit is given up, whether it ends or not.
bool givesUp() {
    QObject owner;
    SlowProcess *slot = nullptr;
    int reports = 0;
    bool empty = false;
    MediaExtraction::run(&owner, slot, "ffmpeg", {"Stuck.mkv"}, [&](const QByteArray &data) { ++reports; empty = data.isEmpty(); }, 100);
    const bool reported = waitUntil([&] { return reports > 0; }, {});
    SlowProcess::letKilledEnd();
    return reported && waitUntil([] { return !SlowProcess::stuck(); }, {}) && reports == 1 && empty && !slot;
}

int run() {
    QTemporaryDir directory;
    CHECK(directory.isValid());
    QCoreApplication::setOrganizationName("PlayerSlowFfmpegTests");
    QCoreApplication::setApplicationName("Temporary");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    const auto first = directory.filePath("Stuck.mkv"), next = directory.filePath("Next.mkv");
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=size=64x36:rate=5:duration=2", "-f", "lavfi", "-i", "aevalsrc='0.1*sin(2*PI*440*t)':s=48000:d=2",
                  "-map", "0", "-map", "1", "-c:v", "mpeg4", "-c:a", "flac", next}) && QFile::copy(next, first));

    CHECK(measuresNext(first, next, "ffprobe", false));
    CHECK(measuresNext(first, next, "ffprobe", true));
    CHECK(measuresNext(first, next, "ffmpeg", true));
    CHECK(showsNext(true));
    if (manyFiles()) return 1;
    CHECK(givesUp());

    // Player quits while both are stuck, on this file and on the one before the last.
    CHECK(measuresNext(first, next, "ffmpeg", false) && showsNext(false));
    Loudness loudness([](double, bool) { return true; });
    MediaArtwork artwork([] {});
    const auto before = SlowProcess::stuck();
    loudness.setEnabled(true);
    loudness.opened(first, true, 1);
    loudness.started();
    artwork.request("Stuck.mkv", {"Stuck.mkv"});
    CHECK(before == 2 && waitUntil([&] { return SlowProcess::stuck() == before + 2; }, {&loudness, &artwork}));
    return 0;
}
}

int main(int argc, char **argv) {
    // The stuck program. Longer than the whole test, which ends it.
    if (argc > 1 && !std::strcmp(argv[1], "stuck")) {
        QThread::sleep(1800);
        return 0;
    }
    int result = 0;
    {
        QCoreApplication app(argc, argv);
        result = run();
    }
    // Quitting must not wait for a program that may never end.
    if (SlowProcess::awaited) {
        qCritical("Quitting waited for %d programs", SlowProcess::awaited);
        result = 1;
    }
    SlowProcess::letKilledEnd();
    return result;
}
#include "moc_Loudness.cpp"
