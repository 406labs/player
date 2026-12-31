#include "Loudness.h"
#include "MediaExtraction.h"
#include "PlaybackStore.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <cmath>
#include <utility>

namespace LoudnessScan {
QStringList probeArguments(const QString &path) {
    return {"-v", "error", "-protocol_whitelist", "file,pipe",
            "-show_entries", "stream=index,codec_type:stream_disposition=attached_pic", "-of", "csv=p=0", path};
}

QList<int> parseStreams(const QByteArray &output) {
    QList<int> streams;
    bool picture = false;
    for (const auto &line : output.split('\n')) {
        // index, type, and whether a video stream is only cover art.
        const auto fields = line.trimmed().split(',');
        if (fields.size() < 2) continue;
        bool valid = false;
        const int index = fields[0].toInt(&valid);
        if (!valid || index < 0) continue;
        if (fields[1] == "video" && fields.value(2) != "1") picture = true;
        if (fields[1] == "audio" && !streams.contains(index)) streams.append(index);
    }
    // Music, with or without a cover, is never measured.
    return picture ? streams : QList<int>{};
}

QStringList measureArguments(const QString &path, const QList<int> &streams) {
    // Each stream gets its own scanner, named in order, so the n-th summary belongs to the n-th stream.
    QStringList graph, outputs;
    for (int i = 0; i < streams.size(); ++i) {
        graph << QString("[0:%1]ebur128=framelog=quiet[level%2]").arg(streams[i]).arg(i);
        outputs << "-map" << QString("[level%1]").arg(i);
    }
    // The summaries are logged at the info level.
    return QStringList{"-nostdin", "-hide_banner", "-nostats", "-v", "info", "-threads", "1", "-filter_complex_threads", "1",
                       "-protocol_whitelist", "file,pipe", "-i", path, "-filter_complex", graph.join(';')} +
           outputs + QStringList{"-vn", "-sn", "-dn", "-f", "null", "-"};
}

QMap<int, double> parseLevels(const QByteArray &log, const QList<int> &streams) {
    static const QRegularExpression summary(
        R"(\[Parsed_ebur128_(\d+) @ [^\]]*\] Summary:\s+Integrated loudness:\s+I:\s+(-?\d+(?:\.\d+)?) LUFS)");
    QMap<int, double> levels;
    for (auto it = summary.globalMatch(QString::fromUtf8(log)); it.hasNext();) {
        const auto match = it.next();
        const int scanner = match.captured(1).toInt();
        if (scanner >= 0 && scanner < streams.size()) levels.insert(streams[scanner], match.captured(2).toDouble());
    }
    // A run cut short reports only some streams, or none.
    if (levels.size() != streams.size()) return {};
    return levels;
}

double gain(double lufs) {
    if (!std::isfinite(lufs) || lufs <= silence) return 0;
    return std::round(qBound(cutFloor, reference - lufs, boostCap) * 10) / 10;
}

std::optional<Snapshot> snapshot(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile()) return {};
    return Snapshot{PlaybackStore::identity(path), info.size(), info.lastModified().toMSecsSinceEpoch()};
}

std::optional<QMap<int, double>> stored(const QString &path) {
    const auto file = snapshot(path);
    return file ? stored(*file) : std::nullopt;
}

std::optional<QMap<int, double>> stored(const Snapshot &file) {
    const auto entry = QJsonDocument::fromJson(QSettings().value("loudness/" + file.identity).toByteArray()).object();
    if (entry["method"].toInt() != method || entry["size"].toInteger(-1) != file.size ||
        entry["modified"].toInteger(-1) != file.modified) return {};
    QMap<int, double> levels;
    const auto saved = entry["levels"].toObject();
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        bool valid = false;
        const int stream = it.key().toInt(&valid);
        if (valid && it.value().isDouble()) levels.insert(stream, it.value().toDouble());
    }
    if (levels.isEmpty()) return {};
    return levels;
}

void store(const Snapshot &file, const QMap<int, double> &levels) {
    QJsonObject saved;
    for (auto it = levels.begin(); it != levels.end(); ++it) saved.insert(QString::number(it.key()), it.value());
    const QJsonObject entry{{"method", method}, {"size", file.size}, {"modified", file.modified}, {"levels", saved}};
    QSettings().setValue("loudness/" + file.identity, QString::fromUtf8(QJsonDocument(entry).toJson(QJsonDocument::Compact)));
}
}

namespace {
// A new gain moves in twenty steps over a second, linear in dB.
constexpr int rampSteps = 20;
}

Loudness::Loudness(Apply apply) : apply(std::move(apply)) {
    // Measuring waits a moment, so it never competes with opening the file.
    settle.setSingleShot(true);
    settle.setInterval(settlePause);
    connect(&settle, &QTimer::timeout, this, &Loudness::refresh);
    ramp.setInterval(50);
    connect(&ramp, &QTimer::timeout, this, &Loudness::step);
    retry.setSingleShot(true);
    connect(&retry, &QTimer::timeout, this, &Loudness::refresh);
    deadline.setSingleShot(true);
    deadline.setInterval(timeLimit);
    connect(&deadline, &QTimer::timeout, this, [this] {
        const auto path = running;
        cancel();
        // Another run would most likely take as long.
        done.insert(path);
        refresh();
    });
}

Loudness::~Loudness() { MediaExtraction::stop(process); }

void Loudness::setEnabled(bool value) {
    if (on == value) return;
    on = value;
    if (video && !current.isEmpty()) rampTo(on ? storedGain() : 0);
    emit changed();
    refresh();
}

double Loudness::storedGain() const {
    if (stream < 0 || !playingFile) return 0;
    // Looked up each time, because a measurement can end at any moment, even while the file opens.
    const auto levels = LoudnessScan::stored(*playingFile);
    return levels && levels->contains(stream) ? LoudnessScan::gain(levels->value(stream)) : 0;
}

double Loudness::opened(const QString &path, bool isVideo, int selected, const std::optional<LoudnessScan::Snapshot> &file) {
    ramp.stop();
    settle.stop();
    current = path;
    video = isVideo;
    stream = selected;
    playingFile = file;
    playing = false;
    next.clear();
    done.clear();
    failures.clear();
    target = applied = on && video ? storedGain() : 0;
    emit changed();
    refresh();
    return applied;
}

void Loudness::started() {
    if (current.isEmpty() || playing) return;
    playing = true;
    settle.start();
}

double Loudness::streamChanged(int selected) {
    if (current.isEmpty()) return 0;
    stream = selected;
    if (!video) return applied;
    ramp.stop();
    target = applied = on ? storedGain() : 0;
    emit changed();
    return applied;
}

void Loudness::setNext(const QString &path) {
    if (path == next) return;
    next = path;
    refresh();
}

void Loudness::leaving(const QString &opening) {
    if (running != opening) cancel();
    if (running.isEmpty()) looking.drop();
    ramp.stop();
    settle.stop();
    retry.stop();
    current.clear();
    playingFile.reset();
    video = playing = false;
    stream = -1;
    target = applied = 0;
    emit changed();
}

void Loudness::closed() {
    leaving({});
    next.clear();
    refresh();
}

void Loudness::refresh() {
    if (!on) {
        looking.drop();
        retry.stop();
        cancel();
        return;
    }
    QStringList wanted;
    retry.stop();
    for (const auto &path : {video ? current : QString(), next}) {
        if (path.isEmpty() || done.contains(path)) continue;
        const auto left = failures.contains(path) ? int(failures[path].pause.remainingTime()) : 0;
        if (!left) wanted << path;
        // The timer can end a little early, and then starts once more.
        else if (!retry.isActive() || left < retry.remainingTime()) retry.start(left);
    }
    if (!running.isEmpty()) {
        // The next file may only use the pause of the playing one, and starts over after it.
        const bool inTheWay = running == next && failures.contains(current) && wanted.contains(current);
        // A file that is no longer current or next isn't worth reading to the end.
        if (running == current || (running == next && !inTheWay)) return;
        cancel();
    }
    looking.drop();
    if (!playing || settle.isActive() || wanted.isEmpty()) return;
    struct Found { QString path; std::optional<LoudnessScan::Snapshot> file; };
    looking.ask([wanted]() -> Found {
        // The file as it is before FFmpeg reads it, so a replacement can't take its levels.
        for (const auto &path : wanted)
            if (!LoudnessScan::stored(path)) return {path, LoudnessScan::snapshot(path)};
        return {};
    }, [this](const Found &found) { if (!found.path.isEmpty()) launch(found.path, found.file); });
}

void Loudness::launch(const QString &path, const std::optional<LoudnessScan::Snapshot> &file) {
    running = path;
    // One that isn't there can come back with its drive, but until then there's nothing to start a program for.
    if (!file) return fail();
    probing = true;
    ++runs;
    scanned = file;
    deadline.start();
    run("ffprobe", LoudnessScan::probeArguments(path));
    emit changed();
}

// Each program has its own process, so one that takes its time to end can't hold up or fail the next file.
void Loudness::run(const QString &program, const QStringList &arguments) {
    MediaExtraction::stop(process);
    process = new MediaProcess(this);
    connect(process, &MediaProcess::finished, this, &Loudness::finished);
    connect(process, &MediaProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) fail();
    });
    MediaExtraction::start(process, program, arguments);
}

void Loudness::finished() {
    const bool ok = process->exitStatus() == QProcess::NormalExit && process->exitCode() == 0;
    if (probing) {
        if (!ok) return fail();
        streams = LoudnessScan::parseStreams(process->readAllStandardOutput());
        // A file without audio has nothing to measure.
        if (streams.isEmpty()) return giveUp();
        probing = false;
        run("ffmpeg", LoudnessScan::measureArguments(running, streams));
        return;
    }
    const auto measured = ok ? LoudnessScan::parseLevels(process->readAllStandardError(), streams) : QMap<int, double>{};
    if (measured.isEmpty()) return fail();
    // A file renamed, replaced or rewritten during the run keeps no level.
    looking.ask([path = running, file = *scanned] { return LoudnessScan::snapshot(path) == file; }, [this, measured](bool same) {
        if (!same) return giveUp();
        const auto path = std::exchange(running, QString());
        deadline.stop();
        done.insert(path);
        LoudnessScan::store(*scanned, measured);
        if (path == current) playingFile = scanned;
        if (path == current && on && video) rampTo(storedGain());
        emit changed();
        refresh();
    });
}

void Loudness::fail() {
    auto &failure = failures[running];
    if (++failure.runs > retries) return giveUp();
    failure.pause.setRemainingTime(retryPause);
    ended();
}

void Loudness::giveUp() {
    done.insert(running);
    ended();
}

void Loudness::ended() {
    running.clear();
    deadline.stop();
    emit changed();
    refresh();
}

void Loudness::cancel() {
    if (running.isEmpty()) return;
    looking.drop();
    running.clear();
    deadline.stop();
    MediaExtraction::stop(process);
    emit changed();
}

void Loudness::rampTo(double value) {
    target = value;
    if (applied == target) {
        ramp.stop();
        return;
    }
    from = applied;
    steps = 0;
    ramp.start();
}

void Loudness::step() {
    const bool last = steps + 1 >= rampSteps;
    const double value = last ? target : std::round((from + (target - from) * (steps + 1) / rampSteps) * 100) / 100;
    // A step that can't be applied yet is tried again, so the level never jumps ahead.
    if (!apply(value, last)) return;
    applied = value;
    if (++steps >= rampSteps) ramp.stop();
    emit changed();
}
