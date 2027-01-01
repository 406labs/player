#include "ClipFormat.h"
#include "FinishedFiles.h"
#include "OtherPrograms.h"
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
    QString problem;
    bool stillRunning = false;
    if (!process.waitForFinished(60000)) {
        stillRunning = process.state() != QProcess::NotRunning;
        problem = stillRunning ? "was still running after 60 seconds" : "didn't start: " + process.errorString();
        process.kill();
        process.waitForFinished();
    } else if (process.exitStatus() != QProcess::NormalExit) problem = "crashed";
    else if (process.exitCode() != 0) problem = QString("exited with code %1").arg(process.exitCode());
    const auto printed = process.readAllStandardOutput();
    // FFmpeg on Windows sometimes prints its whole answer and then never ends (#405). Player
    // takes that answer, and so does this test. FFmpeg that stops partway still fails.
    if (stillRunning && args == ClipFormat::encoderCheck() && ClipFormat::answeredEncoderCheck(printed)) {
        qWarning("FFmpeg printed its whole answer but was still running after 60 seconds: %s", qPrintable(args.join(' ')));
        return printed;
    }
    if (!problem.isEmpty())
        qFatal("FFmpeg %s, after printing %lld bytes: %s\n%s", qPrintable(problem), qlonglong(printed.size()), qPrintable(args.join(' ')),
               process.readAllStandardError().constData());
    return printed;
}

// Exports as ClipExport does, extending the lead until a keyframe follows it.
void exportClip(ClipFormat &clip, const QString &folder) {
    clip.lead = 0;
    clip.steadyQuality = ClipFormat::needsSteadyQuality(ffmpeg(ClipFormat::encoderCheck()));
    while (clip.extendLead())
        if (ClipFormat::foundKeyframe(ffmpeg(clip.keyframeCheck()))) break;
    for (const auto &run : clip.exports(QDir(folder))) ffmpeg(run);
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

int frameCount(const QString &file) {
    return ffmpeg({"-i", file, "-map", "0:v:0", "-f", "framecrc", "pipe:1"}).count("\n0,");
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

// The level of the tone in each channel.
QList<double> levels(const QString &file, int channels) {
    const auto sound = ffmpeg({"-i", file, "-map", "0:a:0", "-f", "f32le", "pipe:1"});
    QList<double> power(channels);
    for (qsizetype i = 0; i < sound.size() / 4; ++i) {
        float sample;
        std::memcpy(&sample, sound.constData() + i * 4, 4);
        power[i % channels] += double(sample) * sample;
    }
    // Half a second at 48 kHz, give or take an AAC frame.
    if (sound.size() < 22900 * 4 * channels || sound.size() > 25100 * 4 * channels)
        qFatal("%s has %lld bytes of sound for %d channels", qPrintable(file), qlonglong(sound.size()), channels);
    for (double &channel : power) channel = std::sqrt(2 * channel / (sound.size() / 4 / channels));
    return power;
}

void checkLayouts() {
    QTemporaryDir dir;
    struct Sound { const char *codec, *layout; int channels; };
    for (const Sound &sound : {Sound{"tta", "mono", 1}, {"tta", "stereo", 2}, {"tta", "5.0", 5}, {"tta", "5.1", 6},
                               {"flac", "mono", 1}, {"pcm_s16le", "mono", 1}, {"aac", "mono", 1}}) {
        const QString source = dir.filePath(QString("%1-%2.mkv").arg(sound.codec).arg(sound.channels));
        const QString external = dir.filePath(QString("%1-%2.mka").arg(sound.codec).arg(sound.channels));
        // A different level in every channel shows whether they are kept apart and in order. They need
        // different tones too, or the encoder merges pairs, and 5.1's bass channel is the fourth.
        QStringList tones;
        for (int i = 1; i <= sound.channels; ++i) tones << QString("0.%1*sin(2*PI*%2*t)").arg(i).arg(i == 4 ? 80 : i * 100);
        ffmpeg({"-f", "lavfi", "-i", "color=black:s=64x36:r=25:d=2", "-f", "lavfi", "-i",
                QString("aevalsrc=%1:c=%2:s=48000:d=2").arg(tones.join('|'), sound.layout),
                "-c:v", "mpeg2video", "-c:a", sound.codec, source});
        ffmpeg({"-i", source, "-map", "0:a", "-c", "copy", external});
        for (auto mode : {ClipFormat::Joined, ClipFormat::Audio, ClipFormat::Separate}) {
            for (bool other : {false, true}) {
                QTemporaryDir stage(dir.filePath("clip-XXXXXX"));
                ClipFormat clip;
                clip.source = source;
                clip.range = {2, 1, 1.5};
                clip.name = "Clip";
                clip.videoStream = 0;
                clip.audioStream = other ? 0 : 1;
                clip.audioCodec = sound.codec;
                clip.mode = mode;
                if (other) clip.externalAudio = external;
                exportClip(clip, stage.path());
                const auto heard = levels(stage.filePath(mode == ClipFormat::Joined ? "Clip.mp4" : "Clip.m4a"), sound.channels);
                for (int i = 0; i < sound.channels; ++i)
                    // Older encoders are up to a tenth off at this bitrate, with more than two channels.
                    if (std::abs(heard[i] / ((i + 1) * .1) - 1) > .2 || (i && heard[i] < heard[i - 1] + .05))
                        qFatal("%s %s: channel %d has a level of %g", sound.codec, sound.layout, i, heard[i]);
            }
        }
    }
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

// Each second of these files has its own tone. Reading a clip's samples in a row, without their times, is what
// Apple's players do, so a gap has to be there as silence.
void checkGaps() {
    QTemporaryDir dir;
    const auto drop = [&](const QStringList &input, const char *when, const QString &file) {
        ffmpeg(input + QStringList{"-map", "0", "-c", "copy", "-bsf:a", QString("noise=drop='%1'").arg(when), file});
    };
    const auto tones = [](const char *layout, int from, int to) {
        return QStringList{"-f", "lavfi", "-i", "color=black:s=64x36:r=25:d=" + QString::number(to - from), "-f", "lavfi", "-i",
                           QString("aevalsrc='0.4*sin(2*PI*(400+100*floor(t+%1))*t)':s=48000:d=%2,pan=%3")
                               .arg(from).arg(to - from).arg(layout), "-c:v", "mpeg2video", "-c:a", "ac3"};
    };
    const QString whole = dir.filePath("whole.mkv"), gaps = dir.filePath("gaps.mkv"), change = dir.filePath("change.mkv");
    ffmpeg(tones("stereo|FL=c0|FR=c0", 0, 12) << whole);
    drop({"-i", whole}, "between(pts*tb,3,5)+between(pts*tb,7,8)", gaps);
    const QString late = dir.filePath("late.mkv");
    drop({"-i", whole}, "lt(pts*tb,6)", late);
    // AAC goes up to 96 kHz.
    const QString high = dir.filePath("high.mkv"), highest = dir.filePath("highest.mkv");
    ffmpeg({"-i", late, "-c:v", "copy", "-c:a", "flac", "-ar", "176400", high});
    ffmpeg({"-i", late, "-c:v", "copy", "-c:a", "flac", "-ar", "192000", highest});
    // The sound changes from stereo to 5.1 in the gap.
    ffmpeg(tones("stereo|FL=c0|FR=c0", 0, 4) << dir.filePath("1.mkv"));
    ffmpeg(tones("5.1|FC=c0", 4, 12) << dir.filePath("2.mkv"));
    QFile list(dir.filePath("list"));
    if (!list.open(QIODevice::WriteOnly) || list.write("file 1.mkv\nfile 2.mkv\n") < 0) qFatal("No list of files");
    list.close();
    drop({"-f", "concat", "-i", list.fileName()}, "between(pts*tb,3,5)", change);

    struct Case { QString source, external; double start, end; QList<int> tones; };
    const QList<Case> cases = {
        {whole, {}, 2, 6, {2, 3, 4, 5}}, {gaps, {}, 2, 10, {2, -1, -1, 5, 6, -1, 8, 9}}, {gaps, {}, 4, 8, {-1, 5, 6, -1}},
        {gaps, {}, 1, 5, {1, 2, -1, -1}}, {change, {}, 2, 8, {2, -1, -1, 5, 6, 7}}, {whole, gaps, 2, 10, {2, -1, -1, 5, 6, -1, 8, 9}},
        {late, {}, 4, 8, {-1, -1, 6, 7}}, {late, {}, 1, 4, {-1, -1, -1}}, {gaps, {}, 3.2, 4.8, {-1}},
        {high, {}, 1, 4, {-1, -1, -1}}, {highest, {}, 1, 4, {-1, -1, -1}}};
    for (const auto &test : cases) {
        for (auto mode : {ClipFormat::Joined, ClipFormat::Audio, ClipFormat::Separate}) {
            QTemporaryDir stage(dir.filePath("clip-XXXXXX"));
            ClipFormat clip;
            clip.source = test.source;
            clip.externalAudio = test.external;
            clip.range = {12, test.start, test.end};
            clip.name = "Clip";
            clip.videoStream = 0;
            clip.audioStream = 1;
            clip.mode = mode;
            exportClip(clip, stage.path());
            const QString file = stage.filePath(mode == ClipFormat::Joined ? "Clip.mp4" : "Clip.m4a");
            if (mode != ClipFormat::Audio && frameCount(stage.filePath("Clip.mp4")) != qRound((test.end - test.start) * 25))
                qFatal("%s from %g: the picture isn't complete", qPrintable(QFileInfo(test.source).fileName()), test.start);
            const auto pcm = ffmpeg({"-i", file, "-map", "0:a", "-ac", "1", "-ar", "48000", "-f", "f32le", "pipe:1"});
            for (int second = 0; second < test.tones.size(); ++second) {
                // The middle half of the second, away from the edges of tones and gaps.
                double power = 0, real = 0, imaginary = 0;
                const double step = 2 * M_PI * (400 + 100 * test.tones[second]) / 48000;
                for (qsizetype n = 0; n < 24000; ++n) {
                    const qsizetype at = second * 48000 + 12000 + n;
                    float sample = 0;
                    if (at < pcm.size() / 4) std::memcpy(&sample, pcm.constData() + at * 4, 4);
                    power += double(sample) * sample;
                    real += sample * std::cos(step * n);
                    imaginary += sample * std::sin(step * n);
                }
                // How much of the sound is the expected tone.
                const double match = power > 0 ? 2 * (real * real + imaginary * imaginary) / (24000 * power) : 0;
                if (test.tones[second] < 0 ? power > 1 : power < 100 || match < .9)
                    qFatal("%s from %g: second %d of %s has a power of %g and matches by %g", qPrintable(QFileInfo(test.source).fileName()),
                           test.start, second, qPrintable(QFileInfo(file).fileName()), power, match);
            }
        }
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

// Saves finished clips while another program has one of their files open.
void checkHeldFiles() {
    const auto check = [](bool ok, const char *label) { if (!ok) qFatal("Clip held open check failed: %s", label); };
    QTemporaryDir dir;
    ClipFormat clip;
    clip.name = "Clip";
    clip.videoStream = 0;
    clip.subtitle = "subtitles";
    const auto save = [&](const char *held, int duration, const std::function<bool()> &wanted = {}) {
        QTemporaryDir stage(dir.filePath(".stage-XXXXXX"));
        for (const QString file : {"Clip.mp4", "Clip.srt", ".sound.m4a", ".subtitle-source.srt"}) {
            QFile made(stage.filePath(file));
            check(made.open(QFile::WriteOnly) && made.write("sample") == 6, "stage a file");
        }
        OpenElsewhere other(stage.filePath(held), duration);
        check(bool(other), "another program opens it");
        return clip.publish(stage, wanted);
    };
    // The clips are complete, and nothing else is there.
    const auto saved = [&](int count) {
        const auto everything = QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot;
        const auto folders = QDir(dir.path()).entryList(everything);
        for (const auto &folder : folders) {
            const QDir made(dir.filePath(folder));
            if (made.entryList(everything, QDir::Name) != QStringList({"Clip.mp4", "Clip.srt"}) ||
                QFileInfo(made.filePath("Clip.mp4")).size() != 6 || QFileInfo(made.filePath("Clip.srt")).size() != 6) return false;
        }
        return folders.size() == count;
    };
    check(save("Clip.mp4", 300) == dir.filePath("Clip") && saved(1), "a clip gets its name once it's free");
    check(save(".sound.m4a", 300) == dir.filePath("Clip (2)") && saved(2), "the sound it was made from goes once it's free");
    // Nobody finds a clip they cancelled, or a part of one.
    int asked = 0;
    check(!openFilesAreHeld || (save("Clip.mp4", -1, [&] { return ++asked < 3; }).isEmpty() && asked == 3 && saved(2)),
          "a clip is cancelled while it waits");
    FinishedFiles::patience = 100;
    const auto copying = [&] { return !QDir(dir.path()).entryList({".player-clip-*"}, QDir::Dirs | QDir::Hidden).isEmpty(); };
    check(!openFilesAreHeld || (save("Clip.mp4", -1, [&] { return !copying(); }).isEmpty() && saved(2)), "a clip is cancelled while it's copied");
    // A program that doesn't let go keeps its file, and the clip is a copy.
    check(save("Clip.mp4", -1) == dir.filePath("Clip (3)") && saved(3), "a clip that stays open is copied");
    check(save(".subtitle-source.srt", -1) == dir.filePath("Clip (4)") && saved(4), "the subtitles it was made from stay open");
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    checkHeldFiles();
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
    check(clip.validate().isEmpty() && !clip.missing().isEmpty() && touch(clip.source) && clip.missing().isEmpty(), "local source");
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
    check(!clip.missing().isEmpty() && touch(clip.externalAudio) && clip.validate().isEmpty() && clip.missing().isEmpty(), "separate audio");
    QTemporaryDir staging(dir.filePath(".stage-XXXXXX"));
    const auto runs = clip.exports(QDir(staging.path()));
    check(runs.size() == 2 && runs[0].contains(clip.externalAudio) && runs[0].contains("0:2") && runs[0].count("-ss") == 1 &&
          runs[0].count("-i") == 1 && runs[0].count("-n") == 1 && !runs[0].contains("-c:v"), "sound has a run of its own");
    check(runs[1].contains("0:4") && runs[1].contains("1:5") && runs[1].count("-ss") == 1 && runs[1].count("-i") == 2 &&
          runs[1].count("-n") == 2 && !runs[1].contains("-dec"), "preserve stream maps and scan subtitles from zero");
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
    const auto audio = clip.exports(QDir(dir.path()));
    check(audio.size() == 2 && audio[1].contains("0:s:0") && !audio[0].contains("-c:v") && !audio[1].contains("-c:v"),
          "external caption stream and audio only");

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
    check(ClipFormat::answeredEncoderCheck("  -aac_pce           <boolean>    E...A......\n\n\nExiting with exit code 0\n") &&
          ClipFormat::answeredEncoderCheck("  -aac_pce\r\n\r\n\r\nExiting with exit code 0\r\n") &&
          !ClipFormat::answeredEncoderCheck("Encoder aac [AAC (Advanced Audio Coding)]:\n    General capabilities: dr1 delay \n") &&
          !ClipFormat::answeredEncoderCheck(""), "a complete encoder check is known");
    ClipFormat sound;
    sound.audioStream = 0;
    sound.mode = ClipFormat::Audio;
    sound.audioCodec = "flac";
    check(!sound.exports(QDir()).value(0).join(' ').contains("aformat"), "codecs that name their layouts need no filter");
    sound.audioCodec = "tta";
    check(sound.exports(QDir()).value(0).join(' ').contains("aformat"), "TTA layouts get a name");
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) qInfo("Skipping clip exports. FFmpeg unavailable.");
    else {
        checkLayouts();
        checkGaps();
        checkSilence();
        checkFileEnd();
        checkContainers();
    }
    return 0;
}
