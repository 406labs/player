#include "Loudness.h"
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
    return {"-v", "error", "-protocol_whitelist", "file,pipe", "-select_streams", "a",
            "-show_entries", "stream=index", "-of", "csv=p=0", path};
}

QList<int> parseStreams(const QByteArray &output) {
    QList<int> streams;
    for (const auto &line : output.split('\n')) {
        bool valid = false;
        const int index = line.trimmed().toInt(&valid);
        if (valid && index >= 0 && !streams.contains(index)) streams.append(index);
    }
    return streams;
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

namespace {
QString key(const QString &path) { return "loudness/" + PlaybackStore::identity(path); }
}

std::optional<QMap<int, double>> stored(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile()) return {};
    const auto entry = QJsonDocument::fromJson(QSettings().value(key(path)).toByteArray()).object();
    if (entry["method"].toInt() != method || entry["size"].toInteger(-1) != info.size() ||
        entry["modified"].toInteger(-1) != info.lastModified().toMSecsSinceEpoch()) return {};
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

void store(const QString &path, const QMap<int, double> &levels) {
    const QFileInfo info(path);
    QJsonObject saved;
    for (auto it = levels.begin(); it != levels.end(); ++it) saved.insert(QString::number(it.key()), it.value());
    const QJsonObject entry{{"method", method}, {"size", info.size()},
                            {"modified", info.lastModified().toMSecsSinceEpoch()}, {"levels", saved}};
    QSettings().setValue(key(path), QString::fromUtf8(QJsonDocument(entry).toJson(QJsonDocument::Compact)));
}
}

namespace {
// A new gain moves in twenty steps over a second, linear in dB.
constexpr int rampSteps = 20;
}

Loudness::Loudness(Apply apply) : apply(std::move(apply)) {
    // Measuring waits a moment, so it never competes with opening the file.
    settle.setSingleShot(true);
    settle.setInterval(2000);
    connect(&settle, &QTimer::timeout, this, &Loudness::refresh);
    ramp.setInterval(50);
    connect(&ramp, &QTimer::timeout, this, &Loudness::step);
    deadline.setSingleShot(true);
    deadline.setInterval(15 * 60 * 1000);
    connect(&deadline, &QTimer::timeout, this, [this] {
        const auto path = running;
        cancel();
        done.insert(path);
        refresh();
    });
    connect(&process, &QProcess::finished, this, &Loudness::finished);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !running.isEmpty()) fail();
    });
}

Loudness::~Loudness() {
    running.clear();
    process.kill();
    process.waitForFinished(1000);
}

void Loudness::setEnabled(bool value) {
    if (on == value) return;
    on = value;
    if (video && !current.isEmpty()) rampTo(on ? storedGain() : 0);
    emit changed();
    refresh();
}

double Loudness::storedGain() const {
    if (stream < 0) return 0;
    const auto levels = LoudnessScan::stored(current);
    return levels && levels->contains(stream) ? LoudnessScan::gain(levels->value(stream)) : 0;
}

double Loudness::opened(const QString &path, bool isVideo, int selected) {
    ramp.stop();
    settle.stop();
    current = path;
    video = isVideo;
    stream = selected;
    playing = false;
    next.clear();
    done.clear();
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
    ramp.stop();
    settle.stop();
    current.clear();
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
    if (!on) { cancel(); return; }
    // A file that is no longer current or next isn't worth reading to the end.
    if (!running.isEmpty()) {
        if (running != current && running != next) cancel();
        else return;
    }
    if (!playing || settle.isActive()) return;
    for (const auto &path : {video ? current : QString(), next}) {
        if (path.isEmpty() || done.contains(path) || LoudnessScan::stored(path)) continue;
        launch(path);
        return;
    }
}

void Loudness::launch(const QString &path) {
    running = path;
    probing = true;
    ++runs;
    deadline.start();
    process.start("ffprobe", LoudnessScan::probeArguments(path));
    emit changed();
}

void Loudness::finished() {
    if (running.isEmpty()) return;
    const bool ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    if (probing) {
        streams = ok ? LoudnessScan::parseStreams(process.readAllStandardOutput()) : QList<int>{};
        // A file without audio has nothing to measure.
        if (streams.isEmpty()) return fail();
        probing = false;
        process.start("ffmpeg", LoudnessScan::measureArguments(running, streams));
        return;
    }
    const auto levels = ok ? LoudnessScan::parseLevels(process.readAllStandardError(), streams) : QMap<int, double>{};
    if (levels.isEmpty()) return fail();
    const auto path = std::exchange(running, QString());
    deadline.stop();
    done.insert(path);
    LoudnessScan::store(path, levels);
    if (path == current && on && video) rampTo(storedGain());
    emit changed();
    refresh();
}

void Loudness::fail() {
    done.insert(std::exchange(running, QString()));
    deadline.stop();
    emit changed();
    refresh();
}

void Loudness::cancel() {
    if (running.isEmpty()) return;
    running.clear();
    deadline.stop();
    process.kill();
    process.waitForFinished(1000);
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
    ++steps;
    const bool last = steps >= rampSteps;
    // A step mpv refuses is left to the next one. Only the last one has to be written.
    const double value = last ? target : std::round((from + (target - from) * steps / rampSteps) * 100) / 100;
    if (apply(value, last)) applied = value;
    if (last) ramp.stop();
    emit changed();
}
