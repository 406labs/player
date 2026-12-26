#include "ClipFormat.h"
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <cmath>
#include <cstring>
#include <limits>

namespace {
QByteArray ffmpeg(const QStringList &args) {
    QProcess process;
    process.start("ffmpeg", QStringList{"-nostdin", "-v", "error"} + args);
    const bool finished = process.waitForFinished(60000);
    if (!finished) {
        process.kill();
        process.waitForFinished();
    }
    if (!finished || process.exitCode() != 0)
        qFatal("FFmpeg failed: %s %s", qPrintable(args.join(' ')), process.readAllStandardError().constData());
    return process.readAllStandardOutput();
}

// Exports as ClipExport does, extending the lead until a keyframe follows it.
void exportClip(ClipFormat &clip, const QString &folder) {
    clip.lead = 0;
    clip.steadyQuality = ClipFormat::needsSteadyQuality(ffmpeg(ClipFormat::encoderCheck()));
    while (clip.extendLead())
        if (ClipFormat::foundKeyframe(ffmpeg(clip.keyframeCheck()))) break;
    ffmpeg(clip.arguments(QDir(folder)));
}

// Every frame shows its number as eight black or white blocks.
QList<int> frameNumbers(const QString &file) {
    const auto pixels = ffmpeg({"-i", file, "-map", "0:v:0", "-vf", "format=gray", "-f", "rawvideo", "pipe:1"});
    QList<int> numbers;
    for (qsizetype at = 0; at + 128 * 16 <= pixels.size(); at += 128 * 16) {
        int number = 0;
        for (int bit = 0; bit < 8; ++bit)
            if (uchar(pixels[at + 8 * 128 + bit * 16 + 8]) > 128) number |= 1 << bit;
        numbers << number;
    }
    return numbers;
}

// When the loud noise starts, in seconds, or -1.
double noiseStart(const QString &file) {
    const auto sound = ffmpeg({"-i", file, "-map", "0:a:0", "-ac", "1", "-ar", "48000", "-f", "s16le", "pipe:1"});
    for (qsizetype at = 0; at + 2 <= sound.size(); at += 2) {
        qint16 sample;
        std::memcpy(&sample, sound.constData() + at, 2);
        if (std::abs(int(sample)) > 6000) return at / 2 / 48000.;
    }
    return -1;
}

// Sounds that start after silence, which FFmpeg 9.1 can encode forever at a fixed bitrate.
void checkSilence() {
    QTemporaryDir dir;
    for (const QString sound : {"random(0)*2-1", "sin(2*PI*1000*t)", "0.3*sin(2*PI*440*t)+0.3*sin(2*PI*554*t)", "0.05*(random(0)*2-1)"}) {
        for (const char *layout : {"mono", "stereo"}) {
            for (int rate : {44100, 48000}) {
                const QString source = dir.filePath("silence.mkv");
                ffmpeg({"-y", "-f", "lavfi", "-i", "color=black:s=64x36:r=25:d=3", "-f", "lavfi", "-i",
                        QString("aevalsrc='if(gte(t,1),%1,0)':s=%2:d=3,aformat=channel_layouts=%3").arg(sound).arg(rate).arg(layout),
                        "-c:v", "mpeg2video", "-c:a", "flac", source});
                for (auto mode : {ClipFormat::Joined, ClipFormat::Audio}) {
                    QTemporaryDir stage(dir.filePath("clip-XXXXXX"));
                    ClipFormat clip;
                    clip.source = source;
                    clip.range = {3, 0, 2};
                    clip.name = "Clip";
                    clip.videoStream = 0;
                    clip.audioStream = 1;
                    clip.mode = mode;
                    exportClip(clip, stage.path());
                    const auto pcm = ffmpeg({"-i", stage.filePath(clip.outputs().first()), "-map", "0:a:0", "-ac", "1", "-ar", "48000",
                                             "-f", "f32le", "pipe:1"});
                    // A second of silence, then the sound. Half a second is too short to cause it.
                    double before = 0, after = 0;
                    const auto samples = pcm.size() / 4;
                    for (qsizetype i = 0; i < samples; ++i) {
                        float sample;
                        std::memcpy(&sample, pcm.constData() + i * 4, 4);
                        if (i < 48000 * .95) before = qMax(before, double(std::abs(sample)));
                        else if (i > 48000 * 1.05) after = qMax(after, double(std::abs(sample)));
                    }
                    if (std::abs(samples / 48000. - 2) > .05 || before > .01 || after < .03)
                        qFatal("%s, %s at %d Hz: %g seconds, %g then %g", qPrintable(sound), layout, rate, samples / 48000., before, after);
                }
            }
        }
    }
}

// A clip close to the end of its file. TTA has a second of sound in every packet, so FFmpeg has read all of
// it before the clip ends. That made it hang now and then, so export the clip a few times.
void checkFileEnd() {
    QTemporaryDir dir;
    const QString source = dir.filePath("end.mkv");
    ffmpeg({"-f", "lavfi", "-i", "color=black:s=64x36:r=25:d=4", "-f", "lavfi", "-i", "aevalsrc=0.1*sin(2*PI*100*t):c=stereo:s=48000:d=4",
            "-c:v", "mpeg2video", "-c:a", "tta", source});
    for (int i = 0; i < 20; ++i) {
        QTemporaryDir stage(dir.filePath("clip-XXXXXX"));
        ClipFormat clip;
        clip.source = source;
        clip.range = {4, 1, 1.5};
        clip.name = "Clip";
        clip.videoStream = 0;
        clip.audioStream = 1;
        clip.mode = ClipFormat::Joined;
        exportClip(clip, stage.path());
        const auto file = stage.filePath("Clip.mp4");
        const auto picture = ffmpeg({"-i", file, "-map", "0:v", "-f", "rawvideo", "-pix_fmt", "gray", "pipe:1"}).size() / (64 * 36);
        const auto sound = ffmpeg({"-i", file, "-map", "0:a", "-ac", "1", "-f", "f32le", "pipe:1"}).size() / 4;
        if (picture < 12 || picture > 14 || std::abs(sound - 24000) > 1100)
            qFatal("Clip near the end has %lld frames and %lld samples", qlonglong(picture), qlonglong(sound));
    }
}

void checkContainers() {
    QTemporaryDir dir;
    QString filter = "null";
    for (int bit = 0; bit < 8; ++bit)
        filter += QString(",drawbox=x=%1:y=0:w=16:h=16:color=white:t=fill:enable='bitand(n,%2)'").arg(bit * 16).arg(1 << bit);
    const QString noise = "aevalsrc='(random(0)-0.5)*(0.01+0.99*gte(t,8.2))':s=48000:d=10";
    ffmpeg({"-f", "lavfi", "-i", noise, "-c:a", "flac", dir.filePath("other.flac")});
    // Keyframes 2 seconds apart, and further apart than the first lead.
    for (int distance : {50, 175}) {
        const QString master = dir.filePath(QString("%1.mkv").arg(distance));
        ffmpeg({"-f", "lavfi", "-i", "color=black:s=128x16:r=25:d=10", "-f", "lavfi", "-i", noise, "-vf", filter,
                "-c:v", "mpeg2video", "-q:v", "2", "-bf", "2", "-g", QString::number(distance), "-sc_threshold", "1000000000",
                "-pix_fmt", "yuv420p", "-c:a", "mp2", master});
        for (const QString suffix : {"mkv", "ts", "m2ts", "mpg"}) {
            const QString source = dir.filePath(QString("%1.%2").arg(distance).arg(suffix));
            if (source != master) ffmpeg({"-i", master, "-c", "copy", source});
            for (double start : {0., .52, 6.52, 7.92}) {
                for (auto mode : {ClipFormat::Joined, ClipFormat::Separate}) {
                    // Only the last clip has the sound that shows whether other audio is in sync.
                    if (mode == ClipFormat::Separate && start < 7) continue;
                    QTemporaryDir stage(dir.filePath("clip-XXXXXX"));
                    ClipFormat clip;
                    clip.source = source;
                    clip.indexed = suffix == "mkv";
                    clip.range = {10, start, start + 1.6};
                    clip.name = "Clip";
                    clip.videoStream = 0;
                    clip.audioStream = 1;
                    clip.mode = mode;
                    if (mode == ClipFormat::Separate) {
                        clip.externalAudio = dir.filePath("other.flac");
                        clip.audioStream = 0;
                    }
                    exportClip(clip, stage.path());
                    const auto frames = frameNumbers(stage.filePath("Clip.mp4"));
                    const double heard = noiseStart(stage.filePath(mode == ClipFormat::Joined ? "Clip.mp4" : "Clip.m4a"));
                    const double expected = start + 1.6 > 8.2 ? 8.2 - start : -1;
                    const int first = int(std::lround(start * 25));
                    // The first timestamps in a file can put the picture up to a frame after the sound.
                    if (frames.size() < 39 || frames.size() > 41 || std::abs(frames.first() - first) > 1 ||
                        std::abs(frames.last() - first - 39) > 1 || std::abs(heard - expected) > .045)
                        qFatal("Clip from %s at %g: %lld frames, %d to %d, noise at %g instead of %g", qPrintable(QFileInfo(source).fileName()),
                               start, qlonglong(frames.size()), frames.value(0, -1), frames.isEmpty() ? -1 : frames.last(), heard, expected);
                }
            }
        }
    }
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto check = [](bool ok, const char *label) { if (!ok) qFatal("Clip format check failed: %s", label); };
    ClipRange range{10, 2, 4};
    range.adjust(false, 3.96, .1);
    check(qFuzzyCompare(range.start, 3.9), "start snaps one frame before end");
    range.adjust(true, 3, .1);
    check(qFuzzyCompare(range.end, 4.), "end never crosses start");
    range.moveTo(10);
    check(qFuzzyCompare(range.start, 9.9) && range.end == 10., "drag stops at end");
    range.moveTo(-1);
    check(range.start == 0 && qFuzzyCompare(range.end, .1), "drag preserves duration");
    range.adjust(false, std::numeric_limits<double>::quiet_NaN(), .1);
    check(range.start == 0 && ClipRange::timestamp(3661.8349) == "01:01:01.834", "timestamp truncates");
    check(ClipFormat::supportsText("ASS") && !ClipFormat::supportsText("hdmv_pgs_subtitle"), "text captions only");
    check(ClipFormat::withoutFonts("1\n00:00:00,000 --> 00:00:02,450\n<font face=\"Verdana\" size=\"55\">{\\an8}Uno de <i>estos</i> días\n"
                                   "morder el polvo.</FONT>\n\n") ==
          "1\n00:00:00,000 --> 00:00:02,450\n{\\an8}Uno de <i>estos</i> días\nmorder el polvo.\n\n", "converted styles drop font tags");

    QTemporaryDir dir;
    check(dir.isValid(), "writable fixture folder");
    const auto touch = [](const QString &path) {
        QFile file(path);
        return file.open(QFile::WriteOnly | QFile::NewOnly) && file.write("sample") == 6;
    };
    ClipFormat clip;
    clip.source = dir.filePath("movie.mkv");
    clip.range = {10, 2, 4};
    clip.name = "Clip";
    clip.videoStream = 4;
    clip.audioStream = 2;
    check(touch(clip.source) && clip.validate().isEmpty(), "local source");
    for (const auto &bad : {"../unsafe", "x:y", ".skip", "NUL", "bad\\file", "end."}) {
        clip.name = bad;
        check(!clip.validate().isEmpty(), "unsafe output name rejected");
    }
    clip.name = "Clip";
    clip.mode = ClipFormat::Separate;
    clip.externalAudio = dir.filePath("alternate.mka");
    clip.subtitle = clip.source;
    clip.subtitleStream = 5;
    clip.scanEnd = 6;
    check(touch(clip.externalAudio) && clip.validate().isEmpty(), "separate audio");
    QTemporaryDir staging(dir.filePath(".stage-XXXXXX"));
    const auto args = clip.arguments(QDir(staging.path()));
    check(args.contains("0:4") && args.contains("1:2") && args.contains("2:5") && args.count("-ss") == 2 &&
          args.count("-i") == 3 && args.count("-n") == 3, "preserve stream maps and scan subtitles from zero");
    check(clip.outputs().size() == 3 && clip.publish(staging).isEmpty(), "never publish incomplete export");
    for (const auto &file : clip.outputs()) check(touch(staging.filePath(file)), "stage output");
    check(touch(dir.filePath("Clip")), "create collision");
    const auto folder = clip.publish(staging);
    check(folder == dir.filePath("Clip (2)") && QFileInfo(dir.filePath("Clip")).size() == 6 &&
          QFileInfo::exists(QDir(folder).filePath("Clip.srt")), "publish without overwriting");
    clip.videoStream = -1;
    check(clip.modes() == QList<ClipFormat::Mode>{ClipFormat::Audio} && !clip.validate().isEmpty(),
          "audio-only excludes video");
    clip.mode = ClipFormat::Audio;
    clip.subtitleStream = -1;
    const auto audio = clip.arguments(QDir(dir.path()));
    check(audio.contains("2:s:0") && !audio.contains("-c:v"), "external caption stream and audio only");

    ClipFormat seek;
    seek.videoStream = 0;
    seek.range = {100, 40, 50};
    check(!seek.extendLead() && seek.lead == 0, "indexed files need no lead");
    seek.indexed = false;
    check(seek.extendLead() && seek.lead == 3 && seek.extendLead() && seek.lead == 12, "lead grows until a keyframe is found");
    check(!seek.extendLead() && seek.lead == 40 && !seek.extendLead(), "lead stops at the start of the file");
    seek.lead = 0;
    seek.mode = ClipFormat::Audio;
    check(!seek.extendLead() && seek.lead == 0, "audio needs no keyframe");
    check(ClipFormat::foundKeyframe("#sar 0: 1/1\n0,      -5310,       1890,     3600,      138, 0x42213647\n") &&
          !ClipFormat::foundKeyframe("#tb 0: 1/90000\n#sar 0: 1/1\n"), "keyframe check output");
    check(ClipFormat::needsSteadyQuality("     nmr             2            E...A...... Noise-to-mask ratio\n") &&
          !ClipFormat::needsSteadyQuality("     twoloop         0            E...A...... Two loop searching method\n"), "encoder check output");
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) qInfo("Skipping clip exports. FFmpeg unavailable.");
    else {
        checkSilence();
        checkFileEnd();
        checkContainers();
    }
    return 0;
}
