#include "Loudness.h"
#include <QCoreApplication>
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
    CHECK(LoudnessScan::parseStreams("1\n2\n\nx\n") == (QList<int>{1, 2}));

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

    // Stored per file and stream.
    CHECK(!LoudnessScan::stored(file("Two.mkv")));
    LoudnessScan::store(file("Two.mkv"), {{2, -14.0}});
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
    LoudnessScan::store(file("Silence.mkv"), silent);
    CHECK(LoudnessScan::stored(file("Silence.mkv")));
    {
        QSettings settings;
        settings.beginGroup("loudness");
        const auto keys = settings.childKeys();
        for (const auto &key : keys)
            settings.setValue(key, settings.value(key).toString().replace(QString("\"method\":%1").arg(LoudnessScan::method), "\"method\":0"));
    }
    CHECK(!LoudnessScan::stored(file("Silence.mkv")));
    qInfo("Loudness checks passed");
    return 0;
}
