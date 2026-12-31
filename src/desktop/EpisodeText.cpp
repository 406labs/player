#include "EpisodeText.h"
#include "JobFolder.h"
#include "LocalTranslation.h"
#include "MatroskaText.h"
#include "MediaExtraction.h"
#include "MediaTypes.h"
#include "ProcessPriority.h"
#include "VideoTracks.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QThread>
#include <QtEndian>
#include <algorithm>

namespace EpisodeText {
namespace {
constexpr qint64 largestFile = 24'000'000;
constexpr int version = 2;
const QByteArray mark = QByteArray("PlayerLines") + char(version);
constexpr int stampSize = 32;

QByteArray digest(const QString &text) {
    return QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
}
QString folderOf(const QString &video) { return QFileInfo(video).absolutePath(); }

QByteArray contents(const QString &path, qint64 most = largestFile) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && file.size() <= most ? file.read(most) : QByteArray();
}

// Runs a program that reads a file, and stops it once it hasn't said anything for a while.
Outcome run(const QString &program, const QStringList &args, QByteArray &output, const Ask &ask,
            const std::shared_ptr<void> &files = {}, const std::function<void(const QByteArray &)> &said = {}) {
    constexpr int patience = 15000;
    auto *process = new MediaProcess;
    // Nothing waits for one whose drive doesn't answer.
    const auto leave = qScopeGuard([&] { MediaExtraction::stop(process, files); });
    process->setStandardErrorFile(MediaProcess::nullDevice());
    QDeadlineTimer limit(patience);
    if (!MediaExtraction::startAndBlock(process, program, args, [&] { return ask() == Turn::Stop || limit.hasExpired(); }))
        return limit.hasExpired() ? Outcome::Silent : Outcome::Stopped;
    if (!process->waitForStarted(3000)) return Outcome::Failed;
    ProcessPriority::lower(process->processId());
    limit.setRemainingTime(patience);
    bool held = false;
    for (auto turn = ask(); turn != Turn::Stop; turn = ask()) {
        if (held != (turn == Turn::Wait)) ProcessPriority::hold(process->processId(), held = !held);
        if (held) limit.setRemainingTime(patience);
        const bool ended = process->waitForFinished(50) || process->state() == QProcess::NotRunning;
        if (const auto part = process->readAllStandardOutput(); !part.isEmpty()) {
            output += part;
            if (said) said(output);
            limit.setRemainingTime(patience);
        }
        if (output.size() > largestFile) return Outcome::Failed;
        if (ended) return process->exitStatus() == QProcess::NormalExit && !process->exitCode() ? Outcome::Read : Outcome::Failed;
        if (limit.hasExpired()) return Outcome::Silent;
    }
    return Outcome::Stopped;
}

QStringList quiet(const QStringList &args) {
    return QStringList{"-nostdin", "-v", "error", "-threads", "1", "-protocol_whitelist", "file,pipe"} + args;
}

QString withoutTags(QString text) {
    static const QRegularExpression drawing(R"(\{[^}]*\\p[1-9][^}]*\})"), tags(R"(\{[^}]*\})");
    // Its letters are the outline of a shape.
    if (text.contains(drawing)) return {};
    return text.remove(tags).replace("\\N", " ").replace("\\n", " ").replace("\\h", " ");
}

bool styled(const QString &codec) { return codec == "ass" || codec == "ssa"; }
QList<SubtitleCue> parse(const QByteArray &source, bool styles) {
    return styles ? parseAss(source) : SubtitleTiming::parseSrt(source);
}

Outcome readOutside(const QVariantMap &track, QList<SubtitleCue> &cues, const Ask &ask) {
    const auto file = track["external"].toString(), codec = track["codec"].toString();
    // These look the same to Player as inside a video. FFmpeg translates the others.
    if (codec == "subrip" || codec == "webvtt" || styled(codec)) {
        cues = parse(contents(file), styled(codec));
        return goesOn(ask) ? Outcome::Read : Outcome::Stopped;
    }
    // Pictures of text.
    if (codec == "idx" || codec == "sup" || codec == "pgs") return Outcome::Read;
    QByteArray output;
    const auto outcome = run("ffmpeg", quiet({"-i", file, "-map", "0:s:0", "-f", "srt", "pipe:1"}), output, ask);
    if (outcome == Outcome::Read) cues = SubtitleTiming::parseSrt(output);
    // One that FFmpeg doesn't know is no reason to leave out the rest.
    return outcome == Outcome::Failed ? Outcome::Read : outcome;
}

// The whole video goes through FFmpeg once, whatever the number of tracks.
Outcome readInside(const Source &source, Text &text, const Ask &ask, const Progress &progress) {
    QByteArray probe;
    if (const auto outcome = run("ffprobe", VideoTracks::probeArguments(source.video), probe, ask); outcome != Outcome::Read) return outcome;
    const auto stage = std::make_shared<JobFolder>(QDir::tempPath() + "/player-lines-XXXXXX");
    if (!stage->isValid()) return Outcome::Failed;
    QStringList args{"-progress", "pipe:1", "-i", source.video};
    const auto file = [&](const Track &track, bool styles) { return stage->filePath(QString::number(track.stream) + (styles ? ".ass" : ".srt")); };
    QList<std::pair<Track, QString>> wanted;
    const auto found = VideoTracks::parse(probe, source.video, source.record);
    for (const auto &entry : found.subtitles) {
        const auto track = entry.toMap();
        if (!track["external"].toString().isEmpty() || !LocalTranslation::textual(track)) continue;
        const Track one{track["key"].toString(), track["lang"].toString(), track["stream"].toInt(), {}};
        const bool styles = styled(track["codec"].toString());
        wanted.append({one, file(one, styles)});
        args << "-map" << QString("0:%1").arg(one.stream) << "-f" << (styles ? "ass" : "srt") << wanted.last().second;
    }
    if (wanted.isEmpty()) return Outcome::Read;
    QByteArray output;
    // With a cut off file, what is there counts.
    const auto outcome = run("ffmpeg", quiet(args), output, ask, stage, [&](const QByteArray &output) {
        const QByteArray name = "out_time_us=";
        const auto at = output.lastIndexOf(name), end = at < 0 ? at : output.indexOf('\n', at);
        if (end > at && found.duration > 0)
            progress(std::clamp(output.mid(at + name.size(), end - at - name.size()).toDouble() / 1000000 / found.duration, 0., 1.));
    });
    if (outcome == Outcome::Silent || outcome == Outcome::Stopped) return outcome;
    for (auto &[track, path] : wanted) {
        track.lines = lines(parse(contents(path), path.endsWith(".ass")));
        if (!track.lines.isEmpty()) text.append(track);
    }
    return text.isEmpty() ? outcome : Outcome::Read;
}
}

SubtitleTiming Source::timing(const Track &track) const {
    return track.stream < 0 ? record.subtitleTiming(track.key) : record.embeddedTiming(track.stream);
}

Source look(const QString &video) {
    Source source;
    source.video = video;
    const QFileInfo info(video);
    if (!info.isFile()) return source;
    source.record = PlaybackStore().load(video);
    VideoTracks tracks;
    tracks.addOutside(video, source.record);
    source.outside = tracks.subtitles;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const auto add = [&hash](const QFileInfo &file) {
        hash.addData(QString("%1|%2|%3\n").arg(file.absoluteFilePath()).arg(file.size()).arg(file.lastModified().toMSecsSinceEpoch()).toUtf8());
    };
    add(info);
    for (const auto &track : std::as_const(source.outside)) add(QFileInfo(track.toMap()["external"].toString()));
    source.stamp = hash.result();
    return source;
}

Source away(const QString &video) {
    Source source;
    source.video = video;
    source.away = true;
    source.stamp = QByteArray(stampSize, 0);
    source.record = PlaybackStore().load(video);
    return source;
}

QList<SubtitleCue> parseAss(const QByteArray &source) {
    const auto seconds = [](QStringView stamp) {
        const auto fields = stamp.trimmed().split(u':');
        return fields.size() == 3 ? fields[0].toInt() * 3600 + fields[1].toInt() * 60 + fields[2].toDouble() : -1.;
    };
    QList<SubtitleCue> cues;
    for (const auto &row : SubtitleTiming::decoded(source).split('\n')) {
        if (!row.startsWith("Dialogue:")) continue;
        const auto start = seconds(row.section(',', 1, 1)), end = seconds(row.section(',', 2, 2));
        const auto text = withoutTags(row.section(',', 9).trimmed());
        if (start >= 0 && end > start && !text.isEmpty()) cues.append({start, end, text});
    }
    return cues;
}

LineMatch::Lines lines(QList<SubtitleCue> cues) {
    std::stable_sort(cues.begin(), cues.end(), [](const SubtitleCue &a, const SubtitleCue &b) { return a.start < b.start; });
    QList<LineMatch::Line> result;
    // A moving sign can be a line for each picture, all with the same words.
    QHash<QString, qsizetype> latest;
    for (const auto &cue : std::as_const(cues)) {
        const auto line = LineMatch::line(cue.start, cue.end, LineMatch::plain(cue.text));
        if (line.folded.isEmpty()) continue;
        const auto before = latest.constFind(line.folded);
        if (before != latest.cend() && line.start <= result.at(*before).end + .5) {
            result[*before].end = std::max(result.at(*before).end, line.end);
            continue;
        }
        latest.insert(line.folded, result.size());
        result.append(line);
    }
    return LineMatch::Lines(result);
}

bool goesOn(const Ask &ask) {
    for (auto turn = ask(); turn != Turn::Go; turn = ask()) {
        if (turn == Turn::Stop) return false;
        QThread::msleep(50);
    }
    return true;
}

Outcome read(const Source &source, Text &text, const Ask &ask, const Progress &progress) {
    text.clear();
    std::optional<QList<MatroskaText::Track>> indexed;
    {
        QFile file(source.video);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return Outcome::Failed;
        indexed = MatroskaText::read(file, [&](double part) {
            progress(part);
            return !goesOn(ask);
        });
    }
    if (!goesOn(ask)) return Outcome::Stopped;
    auto outcome = Outcome::Read;
    if (indexed) {
        for (const auto &track : std::as_const(*indexed)) {
            QList<SubtitleCue> cues;
            for (const auto &cue : track.cues) {
                const auto words = SubtitleTiming::decoded(cue.text);
                // The first eight fields say how it looks.
                cues.append({cue.start, cue.end, styled(track.codec) ? withoutTags(words.section(',', 8)) : words});
            }
            auto found = lines(cues);
            if (!found.isEmpty()) text.append({PlaybackStore::trackKey(false, 0, track.stream, track.codec, track.title, track.language),
                                               track.language, track.stream, std::move(found)});
        }
    } else outcome = readInside(source, text, ask, progress);
    if (outcome == Outcome::Silent || outcome == Outcome::Stopped) return outcome;
    for (const auto &entry : source.outside) {
        const auto track = entry.toMap();
        QList<SubtitleCue> cues;
        if (const auto result = readOutside(track, cues, ask); result != Outcome::Read) return result;
        auto found = lines(cues);
        if (!found.isEmpty()) text.append({track["key"].toString(), track["lang"].toString(), -1, std::move(found)});
    }
    // Subtitle files help even with a video that can't be read.
    return text.isEmpty() ? outcome : Outcome::Read;
}

Shelf::Shelf(const QString &folder, qint64 limit) : folder(folder), limit(limit) {}

QString Shelf::path(const QString &video) const {
    return folder + "/" + digest(folderOf(video)) + "-" + digest(video) + ".lines";
}

// It comes with its size.
static QString readName(QIODevice &file) {
    const auto size = file.read(2);
    return size.size() == 2 ? QString::fromUtf8(file.read(std::min<quint16>(1000, qFromBigEndian<quint16>(size.constData())))) : QString();
}

QStringList Shelf::names(const QString &from) const {
    QStringList result;
    if (folder.isEmpty()) return result;
    const auto start = digest(QDir(from).absolutePath()) + "-";
    for (const auto &saved : QDir(folder).entryList({QString::fromLatin1(start) + "*.lines"}, QDir::Files)) {
        QFile file(folder + "/" + saved);
        if (!file.open(QIODevice::ReadOnly) || file.read(mark.size()) != mark || file.read(stampSize).size() != stampSize) continue;
        // Its own name says whether this is the one.
        if (const auto name = readName(file); !name.isEmpty() && path(QDir(from).filePath(name)) == file.fileName()) result << name;
    }
    sortNaturally(result);
    return result;
}

std::optional<Text> Shelf::load(const Source &source) const {
    if (folder.isEmpty() || source.stamp.isEmpty()) return {};
    QFile file(path(source.video));
    if (!file.open(QIODevice::ReadOnly) || file.size() > largestFile) return {};
    if (file.read(mark.size()) != mark) return {};
    if (const auto stamp = file.read(stampSize); stamp.size() != stampSize || (!source.away && stamp != source.stamp)) return {};
    readName(file);
    const auto packed = file.readAll();
    // It starts with the size it unpacks to.
    if (packed.size() < 4 || qFromBigEndian<quint32>(packed.constData()) > largestFile) return {};
    const auto data = qUncompress(packed);
    QDataStream in(data);
    in.setVersion(QDataStream::Qt_6_4);
    Text text;
    qint32 tracks = 0;
    in >> tracks;
    for (int i = 0; i < tracks && in.status() == QDataStream::Ok; ++i) {
        Track track;
        qint32 count = 0;
        in >> track.key >> track.language >> track.stream >> count;
        QList<LineMatch::Line> lines;
        for (int k = 0; k < count && in.status() == QDataStream::Ok; ++k) {
            double start = 0, end = 0;
            QString words;
            in >> start >> end >> words;
            lines.append(LineMatch::line(start, end, words));
        }
        track.lines = LineMatch::Lines(lines);
        text.append(track);
    }
    if (in.status() != QDataStream::Ok || !in.atEnd()) return {};
    file.close();
    // What was used last goes last when there's no more room.
    if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)) file.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
    return text;
}

void Shelf::save(const Source &source, const Text &text) const {
    if (folder.isEmpty() || source.stamp.isEmpty()) return;
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_4);
    out << qint32(text.size());
    for (const auto &track : text) {
        out << track.key << track.language << qint32(track.stream) << qint32(track.lines.size());
        for (qsizetype i = 0; i < track.lines.size(); ++i) {
            const auto line = track.lines.at(i);
            out << line.start << line.end << line.text;
        }
    }
    const auto name = QFileInfo(source.video).fileName().toUtf8().left(1000);
    data = mark + source.stamp + char(name.size() >> 8) + char(name.size()) + name + qCompress(data);
    const QMutexLocker locker(&lock);
    // It can have been removed from History while it was read.
    if (data.size() > largestFile || !videos || !folders.contains(folderOf(source.video)) || !QDir().mkpath(folder)) return;
    QSaveFile file(path(source.video));
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size()) file.commit();
}

void Shelf::keep(const QStringList &history) {
    const QMutexLocker locker(&lock);
    const QSet<QString> now(history.cbegin(), history.cend());
    if (videos == now) return;
    if (folder.isEmpty()) return;
    for (const auto &video : videos.value_or(QSet<QString>()))
        if (!now.contains(video)) QFile::remove(path(video));
    QSet<QString> left;
    for (const auto &video : now) left.insert(folderOf(video));
    if (!videos || folders != left) {
        QSet<QByteArray> names;
        for (const auto &one : std::as_const(left)) names.insert(digest(one));
        const QDir saved(folder);
        for (const auto &file : saved.entryList(QDir::Files))
            if (!names.contains(file.section('-', 0, 0).toLatin1())) QFile::remove(saved.filePath(file));
    }
    videos = now;
    folders = left;
}

void Shelf::trim() const {
    if (folder.isEmpty()) return;
    const QMutexLocker locker(&lock);
    qint64 used = 0;
    for (const auto &file : QDir(folder).entryInfoList(QDir::Files, QDir::Time)) {
        used += file.size();
        if (used > limit) QFile::remove(file.filePath());
    }
}
}
