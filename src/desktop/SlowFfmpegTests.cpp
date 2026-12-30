// What happens to the next file when FFmpeg takes its time to end, as on a drive that no longer answers.
#include "SlowProcess.h"
#include "TestWait.h"
#include <QImage>
#include <QTemporaryDir>
#include <cstring>

#define CHECK(test) do { if (!(test)) { qCritical("Failure at %d: %s", __LINE__, #test); return 1; } } while (false)

#define MediaProcess SlowProcess
#include "MediaArtwork.h"
#include "Loudness.cpp"
#include "ClipWatch.cpp"
#include "ClipRun.cpp"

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
    loudness.opened(first, true, 1, {});
    loudness.started();
    const auto before = SlowProcess::stuck();
    if (!waitUntil([&] { return SlowProcess::stuck() > before; }, {&loudness})) return false;
    QObject::connect(&loudness, &Loudness::changed, &loudness, [&] {
        if (ends && loudness.measuring() == next) SlowProcess::letKilledEnd();
    });
    loudness.leaving(next);
    loudness.opened(next, true, 1, {});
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
        const auto file = QString("Stuck %1.mkv").arg(i);
        artwork.request(file, {file});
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

// Many programs for one file that can't be read. They mustn't use up the room of the others.
int oneFile() {
    int shown = 0;
    MediaArtwork stuck([] {}), artwork([&] { ++shown; });
    for (int i = 0; i < 10; ++i) {
        stuck.request(QString::number(i), {"Stuck.mkv"});
        QCoreApplication::processEvents();
    }
    CHECK(SlowProcess::stuck() == MediaExtraction::mostEndingPerFile);
    artwork.request("Next.mkv", red);
    CHECK(waitUntil([&] { return shown > 0; }, {&artwork}) && isRed(artwork.image()));
    CHECK(SlowProcess::stuck() == MediaExtraction::mostEndingPerFile);
    // The last one still starts once there is room.
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([] { return MediaExtraction::ending.isEmpty() && SlowProcess::stuck() == 1; }, {}));
    return 0;
}

ClipFormat clipOf(const QString &file) {
    ClipFormat clip;
    clip.source = file;
    clip.name = "Clip";
    clip.range = {2, 0, 1};
    clip.videoStream = 0;
    clip.audioStream = 1;
    clip.audioCodec = "flac";
    return clip;
}
QStringList clipFolders(const QString &directory) { return QDir(directory).entryList({".player-clip-*"}, QDir::Dirs | QDir::Hidden); }

ClipFolder clipFolder(const QString &directory) { return ClipFolder(new JobFolder(QDir(directory).filePath(".player-clip-XXXXXX"))); }

// Exports a clip again after cancelling one whose FFmpeg takes its time to end.
int exports(const QString &directory, const QString &stuck, const QString &next) {
    int reports = 0;
    QString error;
    ClipFolder made;
    ClipRun run([&](const QString &problem, ClipFolder folder) {
        ++reports;
        error = problem;
        made = std::move(folder);
    });
    const auto before = SlowProcess::stuck();
    run.start(clipOf(stuck), clipFolder(directory));
    CHECK(waitUntil([&] { return SlowProcess::stuck() > before; }, {&run}));
    const auto old = clipFolders(directory);
    CHECK(run.running() && !reports && old.size() == 1);
    run.cancel();
    CHECK(!run.running() && reports == 1 && !error.isEmpty() && !made && clipFolders(directory) == old);

    const auto clip = clipOf(next);
    run.start(clip, clipFolder(directory));
    CHECK(waitUntil([&] { return !run.running(); }, {&run}));
    CHECK(reports == 2 && error.isEmpty() && made && !old.contains(QFileInfo(made->path()).fileName()));
    for (const auto &file : clip.outputs()) CHECK(QFileInfo(made->filePath(file)).size() > 0);
    // The first FFmpeg can still write into its folder.
    made.reset();
    CHECK(waitUntil([&] { return clipFolders(directory) == old; }, {}) && SlowProcess::stuck() == before + 1);
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([&] { return clipFolders(directory).isEmpty(); }, {}) && SlowProcess::stuck() == 0);

    // An encoder check that never ends. The export goes on without it.
    SlowProcess::stuckFile = "encoder=";
    run.start(clip, clipFolder(directory));
    CHECK(waitUntil([&] { return !run.running(); }, {&run}));
    SlowProcess::stuckFile = "Stuck";
    CHECK(reports == 3 && error.isEmpty() && made && SlowProcess::stuck() == 1);
    SlowProcess::letKilledEnd();
    CHECK(waitUntil([] { return !SlowProcess::stuck(); }, {}));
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
    if (manyFiles() || oneFile()) return 1;
    CHECK(givesUp());
    if (exports(directory.path(), first, next)) return 1;

    // Player quits while all are stuck, on this file and on the one before the last.
    const auto third = directory.filePath("Stuck clip.mkv");
    CHECK(QFile::copy(next, third) && measuresNext(first, next, "ffmpeg", false) && showsNext(false));
    Loudness loudness([](double, bool) { return true; });
    MediaArtwork artwork([] {});
    ClipRun clip([](const QString &, ClipFolder) {});
    const auto before = SlowProcess::stuck();
    loudness.setEnabled(true);
    loudness.opened(first, true, 1, {});
    loudness.started();
    artwork.request("Stuck.mkv", {"Stuck.mkv"});
    clip.start(clipOf(third), clipFolder(directory.path()));
    CHECK(before == 2 && waitUntil([&] { return SlowProcess::stuck() == before + 3; }, {&loudness, &artwork, &clip}));
    return 0;
}
}

int main(int argc, char **argv) {
    if (argc > 1 && !std::strcmp(argv[1], "stuck")) return beStuck();
    int result = 0;
    {
        QCoreApplication app(argc, argv);
        result = run();
    }
    // Quitting must not wait for a program that may never end.
    if (SlowProcess::awaited) {
        qCritical("Player waited for %d programs", SlowProcess::awaited.load());
        result = 1;
    }
    SlowProcess::letKilledEnd();
    return result;
}
#include "moc_Loudness.cpp"
#include "moc_ClipWatch.cpp"
#include "moc_ClipRun.cpp"
