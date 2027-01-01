#include "ClipFormat.h"
#include "FinishedFiles.h"
#include "JobFolder.h"
#include <QRegularExpression>
#include <cmath>

bool ClipRange::valid() const {
    return std::isfinite(duration) && start >= 0 && end > start && end <= duration;
}

void ClipRange::adjust(bool trailing, double time, double step) {
    if (!valid() || !std::isfinite(time) || !std::isfinite(step) || step <= 0) return;
    const double snapped = std::round(time / step) * step;
    if (trailing) end = qMin(duration, qMax(start + step, snapped));
    else start = qMax(0., qMin(end - step, snapped));
}

void ClipRange::moveTo(double time) {
    if (!valid() || !std::isfinite(time)) return;
    const double length = end - start;
    start = qBound(0., time, duration - length);
    end = qMin(duration, start + length);
}

QString ClipRange::timestamp(double time) {
    const auto ms = std::isfinite(time) && time >= 0 && time < 1e9 ? qint64(time * 1000 + .00001) : 0;
    auto digits = [](qint64 value, int count = 2) { return QString::number(value).rightJustified(count, '0'); };
    return (ms >= 3600000 ? digits(ms / 3600000) + ":" : QString()) +
           digits(ms / 60000 % 60) + ":" + digits(ms / 1000 % 60) + "." + digits(ms % 1000, 3);
}

bool ClipFormat::supportsText(const QString &codec) {
    static const QStringList text = {"srt", "subrip", "vtt", "webvtt", "ass", "ssa", "mov_text",
        "text", "ttml", "sami", "microdvd", "subviewer", "subviewer1", "mpl2", "jacosub", "pjs",
        "realtext", "stl", "vplayer"};
    return text.contains(codec, Qt::CaseInsensitive);
}

QByteArray ClipFormat::withoutFonts(const QByteArray &srt) {
    static const QRegularExpression font(R"(</?font\b[^>]*>)", QRegularExpression::CaseInsensitiveOption);
    return QString::fromUtf8(srt).remove(font).toUtf8();
}

QList<ClipFormat::Mode> ClipFormat::modes() const {
    QList<Mode> available;
    if (videoStream >= 0 && audioStream >= 0) available << Joined;
    if (videoStream >= 0) available << Video;
    if (audioStream >= 0) available << Audio;
    if (videoStream >= 0 && audioStream >= 0) available << Separate;
    return available;
}

QString ClipFormat::validate() const {
    if (!range.valid()) return "Choose an end after the start and within this file.";
    if (!modes().contains(mode)) return "The selected tracks are unavailable.";
    if (!subtitle.isEmpty() && (!std::isfinite(scanEnd) || scanEnd <= 0))
        return "Choose a local text subtitle track with valid timing.";
    // Restrict names to ones that can also be opened on Windows.
    static const QRegularExpression invalid(R"([\\/:*?"<>|\x00-\x1f\x7f])");
    static const QRegularExpression reserved(R"(^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\.|$))",
                                              QRegularExpression::CaseInsensitiveOption);
    if (name.isEmpty() || name != name.trimmed() || name.startsWith('.') || name.endsWith('.') ||
        name.toUtf8().size() > 180 || name.contains(invalid) || name.contains(reserved))
        return "Enter a shorter, valid clip name without slashes, reserved characters or a leading dot.";
    return {};
}

QString ClipFormat::missing() const {
    const auto local = [](const QString &path) {
        return QFileInfo(path).isAbsolute() && QFileInfo(path).isFile();
    };
    if (!local(source) || (mode != Video && !externalAudio.isEmpty() && !local(externalAudio)))
        return "Choose a local source file.";
    if (!subtitle.isEmpty() && !local(subtitle)) return "Choose a local text subtitle track with valid timing.";
    return {};
}

QStringList ClipFormat::outputs() const {
    QStringList files;
    if (mode != Audio) files << name + ".mp4";
    if (mode == Audio || mode == Separate) files << name + ".m4a";
    if (!subtitle.isEmpty()) files << name + (styled ? ".ass" : ".srt");
    return files;
}

namespace {
// Sound that is finished before the picture and then copied into the same file.
const QString joinedSound = ".sound.m4a";

QString seconds(double time) { return QString::number(time, 'f', 6); }
}

bool ClipFormat::extendLead() {
    if (indexed || mode == Audio || lead >= range.start) return false;
    // Broadcasts have a keyframe every second or two. Others can go minutes without one.
    lead = qMin(range.start, lead > 0 ? lead * 4 : 3);
    // The start of the file needs no check.
    return lead < range.start;
}

QStringList ClipFormat::keyframeCheck() const {
    // Copying starts at the first keyframe after the same seek the export makes. Stop short of the
    // clip, because MPEG-PS may only give the time a frame is decoded, slightly before it is shown.
    return {"-nostdin", "-hide_banner", "-loglevel", "error", "-ss", seconds(range.start - lead),
            "-t", seconds(lead - .5), "-i", source, "-map", QString("0:%1").arg(videoStream),
            "-c", "copy", "-frames:v", "1", "-f", "framecrc", "pipe:1"};
}

bool ClipFormat::foundKeyframe(const QByteArray &output) {
    for (const auto &line : output.split('\n'))
        if (line.startsWith("0,")) return true;
    return false;
}

QStringList ClipFormat::encoderCheck() { return {"-hide_banner", "-h", "encoder=aac"}; }

bool ClipFormat::needsSteadyQuality(const QByteArray &output) {
    // The default method since 9.1.
    return output.contains(" nmr ");
}

bool ClipFormat::answeredEncoderCheck(const QByteArray &output) {
    // The last line of FFmpeg's help, even with -v error.
    return output.trimmed().endsWith("\nExiting with exit code 0");
}

QList<QStringList> ClipFormat::exports(const QDir &stage) const {
    const QStringList common = {"-nostdin", "-hide_banner", "-loglevel", "error", "-nostats", "-progress", "pipe:1",
                                "-filter_threads", "1"};
    const QStringList unlabeled = {"-map_metadata", "-1", "-map_chapters", "-1"};
    const QStringList from = {"-ss", seconds(range.start - lead)};
    // The filters end the clip instead of -t. Close to the end of a file, -t can leave FFmpeg waiting forever
    // for sound that it has read but no longer needs.
    const QString end = "end=" + seconds(range.end - range.start + lead);
    const QString sound = stage.filePath(mode == Joined ? joinedSound : name + ".m4a");
    QList<QStringList> runs;

    if (mode != Video) {
        QStringList filters = {"atrim=" + end};
        // FFmpeg doesn't name the layout of TTA sound with one or five channels, and its AAC encoder rejects
        // that. These are the layouts TTA can have, so the filter names those two and leaves the rest alone.
        if (audioCodec == "tta")
            filters << "aformat=channel_layouts=mono|stereo|2.1|quad|5.0|5.1|6.1(back)|7.1(wide-side)";
        // The loopback decoder fails without any sound, so a clip from a silent stretch gets 5 ms of silence.
        filters << "apad=whole_dur=0.005";
        // Apple's players close a gap in the sound, which puts the rest early, so fill it with silence. FFmpeg
        // rebuilds these filters when a recording changes channel layout, and would miss a gap in the same place.
        // As in MediaExtraction::timedAudio, a loopback decoder feeds a second filter that is never rebuilt.
        // This has to be a run of its own. FFmpeg pauses the second filter while sound is ahead of another output,
        // such as the picture, and if silence is left in it then, the whole export can wait forever.
        auto args = common + from + QStringList{"-i", externalAudio.isEmpty() ? source : externalAudio,
            "-map", QString("0:%1").arg(audioStream), "-af", filters.join(','), "-c:a", "pcm_f32le", "-f", "null", "-",
            "-dec", "0:0", "-filter_complex", "[dec:0]aresample=async=1:first_pts=0[sound]"};
        if (lead > 0) args << "-ss" << seconds(lead);
        args << unlabeled << "-map" << "[sound]" << "-c:a" << "aac";
        // At this quality mono and stereo take about as much space as at 192 kbit/s, or up to twice as much.
        if (steadyQuality) args << "-q:a" << "4";
        else args << "-b:a" << "192k";
        runs << args + QStringList{"-movflags", "+faststart", "-n", sound};
    }
    if (mode == Audio && subtitle.isEmpty()) return runs;

    auto args = common;
    int inputs = 0;
    if (mode != Audio) args << from << "-i" << source, ++inputs;
    if (mode == Joined) args << "-i" << sound, ++inputs;
    // A distinct, unseeked input keeps captions that span the start of the cut.
    if (!subtitle.isEmpty()) args << "-i" << subtitle;
    if (mode != Audio) {
        // Output -ss would also cut the start of the finished sound, which the lead isn't part of.
        const QString cut = lead > 0 ? QString("trim=start=%1:%2,setpts=PTS-%1/TB").arg(seconds(lead), end) : "trim=" + end;
        args << unlabeled << "-map" << QString("0:%1").arg(videoStream) << "-c:v" << "libx264" << "-preset" << "fast"
             << "-crf" << "18" << "-threads" << "2" << "-vf" << cut + ",scale=trunc(iw/2)*2:trunc(ih/2)*2"
             << "-pix_fmt" << "yuv420p";
        if (mode == Joined) args << "-map" << "1:0" << "-c:a" << "copy";
        else args << "-an";
        args << "-sn" << "-dn" << "-movflags" << "+faststart" << "-n" << stage.filePath(name + ".mp4");
    }
    if (!subtitle.isEmpty()) {
        const QString stream = subtitleStream < 0 ? "s:0" : QString::number(subtitleStream);
        args << "-t" << seconds(scanEnd) << "-map" << QString("%1:%2").arg(inputs).arg(stream) << unlabeled
             << "-vn" << "-an" << "-dn" << "-c:s" << (copySrt ? "copy" : styled ? "ass" : "srt")
             << "-n" << stage.filePath(styled ? ".subtitle-source.ass" : ".subtitle-source.srt");
    }
    return runs << args;
}

QString ClipFormat::publish(QTemporaryDir &stage, const std::function<bool()> &wanted, bool copied) const {
    using FinishedFiles::Outcome;
    if (!stage.isValid()) return {};
    const QDir made(stage.path());
    const auto files = outputs();
    for (const QString &file : files)
        if (QFileInfo(made.filePath(file)).size() <= 0) return {};
    // What the clip was made from doesn't belong in it. Those files are hidden, and a clip's own never are.
    auto sources = made.entryList({".*"}, QDir::Files | QDir::Hidden | QDir::System);
    QDir parent = QFileInfo(stage.path()).dir();
    for (int i = 1; i <= 10000; ++i) {
        const QString path = parent.filePath(i == 1 ? name : name + QString(" (%1)").arg(i));
        if (QFileInfo::exists(path)) continue;
        const auto outcome = FinishedFiles::persist([&] {
            for (; !sources.isEmpty(); sources.removeFirst())
                if (const auto gone = FinishedFiles::remove(made.filePath(sources.first())); gone != Outcome::Done) return gone;
            return FinishedFiles::renameFolder(stage.path(), path);
        }, wanted);
        if (outcome == Outcome::Done) {
            stage.setAutoRemove(false);
            return path;
        }
        if (outcome == Outcome::Taken) continue;
        if (outcome == Outcome::Failed || copied) return {};
        // A program that has a file open for longer usually still lets others read it. The copy gets its name only once
        // it's complete.
        JobFolder copy(parent.filePath(".player-clip-XXXXXX"));
        for (const QString &file : files)
            if (!QFile::copy(made.filePath(file), copy.filePath(file)) || (wanted && !wanted())) return {};
        return publish(copy, wanted, true);
    }
    return {};
}
