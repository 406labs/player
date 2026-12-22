#include "ClipFormat.h"
#include <QCoreApplication>
#include <QFile>
#include <limits>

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
    return 0;
}
