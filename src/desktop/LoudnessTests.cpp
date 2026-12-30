#include "Loudness.h"
#include "TestWait.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTimer>
#include <QDebug>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <cmath>

#define CHECK(test, ...) do { if (!(test)) { qCritical() << __LINE__ << #test __VA_ARGS__; return 1; } } while (false)

namespace {
bool ffmpeg(const QStringList &args) {
    return QProcess::execute("ffmpeg", QStringList{"-nostdin", "-v", "error", "-y"} + args) == 0;
}

QByteArray output(const QString &program, const QStringList &args, bool errors) {
    QProcess process;
    process.start(program, args);
    if (!process.waitForFinished(120000) || process.exitCode() != 0) return {};
    return errors ? process.readAllStandardError() : process.readAllStandardOutput();
}

// What FFmpeg's scanner reports for one stream on its own.
double alone(const QString &path, int stream) {
    static const QRegularExpression level(R"(I:\s+(-?\d+(?:\.\d+)?) LUFS)");
    const auto log = output("ffmpeg", {"-nostdin", "-hide_banner", "-nostats", "-i", path, "-map", "0:" + QString::number(stream),
                                       "-af", "ebur128=framelog=quiet", "-f", "null", "-"}, true);
    const auto match = level.match(QString::fromUtf8(log));
    return match.hasMatch() ? match.captured(1).toDouble() : NAN;
}

bool within(double a, double b, double tolerance = .5) { return std::abs(a - b) <= tolerance; }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    CHECK(directory.isValid());
    app.setOrganizationName("PlayerLoudnessTests");
    app.setApplicationName("Temporary");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    const auto file = [&](const char *name) { return directory.filePath(name); };

    // The gain rule: the reference level, both caps and the silence gate.
    CHECK(LoudnessScan::gain(-30) == 7.0 && LoudnessScan::gain(-14) == -9.0, << LoudnessScan::gain(-30) << LoudnessScan::gain(-14));
    CHECK(LoudnessScan::gain(-45) == 10.0 && LoudnessScan::gain(-50) == 10.0 && LoudnessScan::gain(-1) == -20.0);
    CHECK(LoudnessScan::gain(-70) == 0 && LoudnessScan::gain(-90) == 0 && LoudnessScan::gain(NAN) == 0);
    CHECK(LoudnessScan::gain(-23.04) == 0 && LoudnessScan::gain(-26.26) == 3.3, << LoudnessScan::gain(-26.26));

    // A log without every summary yields nothing rather than a wrong level.
    CHECK(LoudnessScan::parseLevels({}, {1}).isEmpty());
    CHECK(LoudnessScan::parseLevels("garbage\n[Parsed_ebur128_0 @ 0x1] Summary:\n\n  Integrated", {1}).isEmpty());
    const QByteArray one = "[Parsed_ebur128_0 @ 0x55] Summary:\n\n  Integrated loudness:\n    I:         -31.4 LUFS\n";
    CHECK(LoudnessScan::parseLevels(one, {1, 2}).isEmpty());
    CHECK(LoudnessScan::parseLevels(one, {3}) == (QMap<int, double>{{3, -31.4}}));
    CHECK(LoudnessScan::parseStreams("0,video,0\n1,audio,0\n2,audio,0\n\nx\n") == (QList<int>{1, 2}));
    CHECK(LoudnessScan::parseStreams("0,audio,0\n1,video,1\n").isEmpty());

    // A short video with a quiet tone and a loud one in two audio streams, and one with digital silence.
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=size=64x36:rate=5:duration=12",
                  "-f", "lavfi", "-i", "aevalsrc='0.02*sin(2*PI*440*t)|0.02*sin(2*PI*440*t)':s=48000:d=12",
                  "-f", "lavfi", "-i", "aevalsrc='0.25*sin(2*PI*440*t)|0.25*sin(2*PI*440*t)':s=48000:d=12",
                  "-map", "0:v", "-map", "1:a", "-map", "2:a", "-c:v", "mpeg4", "-c:a", "flac", file("Two.mkv")}));
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=size=64x36:rate=5:duration=6", "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo:d=6",
                  "-map", "0:v", "-map", "1:a", "-c:v", "mpeg4", "-c:a", "flac", file("Silence.mkv")}));
    CHECK(ffmpeg({"-f", "lavfi", "-i", "color=size=64x36:rate=5:duration=6", "-c:v", "mpeg4", file("Mute.mkv")}));

    const auto streams = LoudnessScan::parseStreams(output("ffprobe", LoudnessScan::probeArguments(file("Two.mkv")), false));
    CHECK(streams == (QList<int>{1, 2}), << streams);
    const auto levels = LoudnessScan::parseLevels(output("ffmpeg", LoudnessScan::measureArguments(file("Two.mkv"), streams), true), streams);
    CHECK(levels.size() == 2, << "ffmpeg lacks ebur128 or changed its summary" << levels);
    CHECK(within(levels[1], alone(file("Two.mkv"), 1)) && within(levels[2], alone(file("Two.mkv"), 2)), << levels);
    CHECK(within(levels[2] - levels[1], 20 * std::log10(.25 / .02)), << levels);

    const auto quiet = LoudnessScan::parseStreams(output("ffprobe", LoudnessScan::probeArguments(file("Silence.mkv")), false));
    const auto silent = LoudnessScan::parseLevels(output("ffmpeg", LoudnessScan::measureArguments(file("Silence.mkv"), quiet), true), quiet);
    CHECK(silent.size() == 1 && LoudnessScan::gain(silent.first()) == 0, << silent);
    CHECK(LoudnessScan::parseStreams(output("ffprobe", LoudnessScan::probeArguments(file("Mute.mkv")), false)).isEmpty());
    // Music has nothing to measure, even with cover art, which FFmpeg lists as a video stream.
    CHECK(ffmpeg({"-f", "lavfi", "-i", "aevalsrc='0.1*sin(2*PI*440*t)':s=48000:d=4", "-c:a", "aac", file("Song.m4a")}));
    CHECK(ffmpeg({"-f", "lavfi", "-i", "aevalsrc='0.1*sin(2*PI*440*t)':s=48000:d=4", "-f", "lavfi", "-i", "color=size=64x64:duration=1",
                  "-map", "0", "-map", "1", "-frames:v", "1", "-c:a", "aac", "-c:v", "mjpeg", "-disposition:v", "attached_pic", file("Cover.m4a")}));
    for (const char *song : {"Song.m4a", "Cover.m4a"})
        CHECK(LoudnessScan::parseStreams(output("ffprobe", LoudnessScan::probeArguments(file(song)), false)).isEmpty(), << song);

    // Stored per file and stream.
    CHECK(!LoudnessScan::stored(file("Two.mkv")));
    LoudnessScan::store(*LoudnessScan::snapshot(file("Two.mkv")), {{2, -14.0}});
    const auto saved = LoudnessScan::stored(file("Two.mkv"));
    CHECK(saved && saved->contains(2) && !saved->contains(1) && saved->value(2) == -14.0);
    // A rename on the same volume keeps the entry.
    CHECK(QFile::rename(file("Two.mkv"), file("Renamed.mkv")));
    CHECK(LoudnessScan::stored(file("Renamed.mkv")));
    // A rewrite with a new size makes it stale.
    {
        QFile media(file("Renamed.mkv"));
        CHECK(media.open(QIODevice::Append) && media.write("x", 1) == 1);
    }
    CHECK(!LoudnessScan::stored(file("Renamed.mkv")));
    // So does an older method.
    LoudnessScan::store(*LoudnessScan::snapshot(file("Silence.mkv")), silent);
    CHECK(LoudnessScan::stored(file("Silence.mkv")));
    {
        QSettings settings;
        settings.beginGroup("loudness");
        const auto keys = settings.childKeys();
        for (const auto &key : keys)
            settings.setValue(key, settings.value(key).toString().replace(QString("\"method\":%1").arg(LoudnessScan::method), "\"method\":0"));
    }
    CHECK(!LoudnessScan::stored(file("Silence.mkv")));
    {
        // A file replaced while FFmpeg reads it keeps no level: the original's would otherwise be
        // stored for the replacement. The original is long enough to still be read when it moves.
        CHECK(ffmpeg({"-f", "lavfi", "-i", "color=size=64x36:rate=1:duration=1200",
                      "-f", "lavfi", "-i", "aevalsrc='0.25*sin(2*PI*440*t)|0.25*sin(2*PI*440*t)':s=48000:d=1200",
                      "-c:v", "mpeg4", "-c:a", "flac", file("Swap.mkv")}));
        Loudness controller([](double, bool) { return true; });
        controller.setEnabled(true);
        controller.opened(file("Swap.mkv"), true, 1, {});
        controller.started();
        bool swapped = false;
        QEventLoop loop;
        QElapsedTimer clock, reading;
        clock.start();
        QTimer tick;
        QObject::connect(&tick, &QTimer::timeout, &loop, [&] {
            const bool running = controller.measuring() == file("Swap.mkv");
            if (running && !reading.isValid()) reading.start();
            // Past the stream list, while FFmpeg reads the twenty minutes of sound.
            if (!swapped && running && reading.elapsed() > 300) {
#ifdef Q_OS_WIN
                // Windows doesn't move a file that FFmpeg has open, and Qt would copy all of it before giving up.
                QFile silence(file("Silence.mkv")), media(file("Swap.mkv"));
                swapped = silence.open(QIODevice::ReadOnly) && media.open(QIODevice::WriteOnly) && media.write(silence.readAll()) > 0;
#else
                swapped = QFile::rename(file("Swap.mkv"), file("Original.mkv")) && QFile::copy(file("Silence.mkv"), file("Swap.mkv"));
#endif
            }
            if ((swapped && !running) || clock.elapsed() > 60000) loop.quit();
        });
        tick.start(20);
        loop.exec();
        CHECK(swapped && controller.measuring().isEmpty(), << swapped << clock.elapsed());
        CHECK(!LoudnessScan::stored(file("Swap.mkv")), << "the replacement got the original's level" << LoudnessScan::stored(file("Swap.mkv"))->value(1));
    }
    {
        // The next file's measurement ends while that file is still opening, after Player has asked its drive about it.
        LoudnessScan::store(*LoudnessScan::snapshot(file("Silence.mkv")), silent);
        const auto next = file("Renamed.mkv");
        Loudness controller([](double, bool) { return true; });
        controller.setEnabled(true);
        controller.opened(file("Silence.mkv"), true, 1, {});
        controller.started();
        controller.setNext(next);
        CHECK(waitUntil([&] { return controller.measuring() == next; }, {&controller}));
        const auto asked = LoudnessScan::snapshot(next);
        controller.leaving(next);
        CHECK(waitUntil([&] { return controller.measuring().isEmpty(); }, {&controller}) && LoudnessScan::stored(next));
        const double gain = controller.opened(next, true, 2, asked);
        CHECK(gain != 0 && gain == LoudnessScan::gain(LoudnessScan::stored(next)->value(2)), << "a level measured while the file opened is lost" << gain);
    }
    qInfo("Loudness checks passed");
    return 0;
}
