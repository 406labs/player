#include "ClipFormat.h"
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
    const auto local = [](const QString &path) {
        return QFileInfo(path).isAbsolute() && QFileInfo(path).isFile();
    };
    if (!local(source) || (mode != Video && !externalAudio.isEmpty() && !local(externalAudio)))
        return "Choose a local source file.";
    if (!subtitle.isEmpty() && (!local(subtitle) || !std::isfinite(scanEnd) || scanEnd <= 0))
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

QStringList ClipFormat::outputs() const {
    QStringList files;
    if (mode != Audio) files << name + ".mp4";
    if (mode == Audio || mode == Separate) files << name + ".m4a";
    if (!subtitle.isEmpty()) files << name + (styled ? ".ass" : ".srt");
    return files;
}

QStringList ClipFormat::arguments(const QDir &stage) const {
    auto seconds = [](double time) { return QString::number(time, 'f', 6); };
    QStringList args = {"-nostdin", "-hide_banner", "-loglevel", "error", "-nostats", "-progress", "pipe:1",
                        "-filter_threads", "1", "-ss", seconds(range.start), "-i", source};
    const bool external = mode != Video && !externalAudio.isEmpty();
    if (external) args << "-ss" << seconds(range.start) << "-i" << externalAudio;
    // A distinct, unseeked input keeps captions that span the start of the cut.
    if (!subtitle.isEmpty()) args << "-i" << subtitle;

    auto media = [&](bool video, bool audio, const QString &file) {
        args << "-t" << seconds(range.end - range.start) << "-map_metadata" << "-1" << "-map_chapters" << "-1";
        if (video) {
            args << "-map" << QString("0:%1").arg(videoStream) << "-c:v" << "libx264" << "-preset" << "fast"
                 << "-crf" << "18" << "-threads" << "2" << "-vf" << "scale=trunc(iw/2)*2:trunc(ih/2)*2"
                 << "-pix_fmt" << "yuv420p";
        } else args << "-vn";
        if (audio) {
            args << "-map" << QString("%1:%2").arg(external ? 1 : 0).arg(audioStream)
                 << "-c:a" << "aac" << "-b:a" << "192k";
        } else args << "-an";
        args << "-sn" << "-dn" << "-movflags" << "+faststart" << "-n" << stage.filePath(file);
    };
    if (mode != Audio) media(true, mode == Joined, name + ".mp4");
    if (mode == Audio || mode == Separate) media(false, true, name + ".m4a");
    if (!subtitle.isEmpty()) {
        const QString stream = subtitleStream < 0 ? "s:0" : QString::number(subtitleStream);
        args << "-t" << seconds(scanEnd) << "-map" << QString("%1:%2").arg(external ? 2 : 1).arg(stream)
             << "-map_metadata" << "-1" << "-map_chapters" << "-1" << "-vn" << "-an" << "-dn"
             << "-c:s" << (copySrt ? "copy" : styled ? "ass" : "srt")
             << "-n" << stage.filePath(styled ? ".subtitle-source.ass" : ".subtitle-source.srt");
    }
    return args;
}

QString ClipFormat::publish(QTemporaryDir &stage) const {
    if (!stage.isValid()) return {};
    for (const QString &file : outputs())
        if (QFileInfo(stage.filePath(file)).size() <= 0) return {};
    QDir parent = QFileInfo(stage.path()).dir();
    for (int i = 1; i <= 10000; ++i) {
        const QString path = parent.filePath(i == 1 ? name : name + QString(" (%1)").arg(i));
        if (QFileInfo::exists(path)) continue;
        if (parent.rename(stage.path(), path)) {
            stage.setAutoRemove(false);
            return path;
        }
        if (!QFileInfo::exists(path)) break;
    }
    return {};
}
