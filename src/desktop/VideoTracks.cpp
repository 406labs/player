#include "VideoTracks.h"
#include "MediaExtraction.h"
#include "MediaTypes.h"
#include "TrackPreferences.h"
#include "TranscriptionLanguage.h"
#include "Volumes.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {
QString plain(const QString &name) {
    return name.normalized(QString::NormalizationForm_C).trimmed();
}

QString codecOf(const QString &subtitle) {
    const auto suffix = QFileInfo(subtitle).suffix().toLower();
    if (suffix == "srt") return QStringLiteral("subrip");
    if (suffix == "vtt") return QStringLiteral("webvtt");
    return suffix == "ssa" ? QStringLiteral("ass") : suffix;
}

// What follows the video's name says what a subtitle file is, as in "Episode 1.signs.es.forced.srt".
QVariantMap describe(const QString &subtitle, const QString &video) {
    QVariantMap fields;
    auto rest = plain(QFileInfo(subtitle).completeBaseName());
    const auto name = plain(QFileInfo(video).completeBaseName());
    if (rest.startsWith(name, Qt::CaseInsensitive)) rest = rest.mid(name.size());
    static const QRegularExpression last(R"([.(\[]([a-z]{2,8}(?:-[a-z0-9]{1,8})*)[)\]]?$)", QRegularExpression::CaseInsensitiveOption);
    for (auto match = last.match(rest); match.hasMatch(); match = last.match(rest)) {
        const auto word = match.captured(1).toLower();
        if (word == "sdh" || word == "hi" || word == "cc") fields["hearing-impaired"] = true;
        else if (word == "forced" || word == "default") fields[word] = true;
        else if (!TranscriptionLanguage::tag(word).isEmpty()) fields["lang"] = word;
        else break;
        rest = rest.left(match.capturedStart()).trimmed();
        if (fields.contains("lang")) break;
    }
    static const QRegularExpression edges(R"(^[\s._-]+|[\s._-]+$)");
    fields["title"] = rest.remove(edges);
    return fields;
}

void select(QVariantList &tracks, int id) {
    for (auto &entry : tracks) {
        auto fields = entry.toMap();
        fields["selected"] = fields["trackId"].toInt() == id;
        entry = fields;
    }
}

int byDefault(const QVariantList &tracks) {
    for (const auto &entry : tracks)
        if (const auto fields = entry.toMap(); fields["default"].toBool()) return fields["trackId"].toInt();
    return tracks.isEmpty() ? -1 : tracks.first().toMap()["trackId"].toInt();
}
}

QStringList VideoTracks::probeArguments(const QString &video) {
    return {"-v", "error", "-protocol_whitelist", "file,pipe", "-show_entries",
        "format=duration,start_time:stream=index,codec_type,codec_name:stream_tags=title,language:"
        "stream_disposition=default,forced,comment,hearing_impaired,visual_impaired,attached_pic", "-of", "json", "-i", video};
}

VideoTracks VideoTracks::parse(const QByteArray &probe, const QString &video, const PlaybackRecord &record) {
    VideoTracks found;
    const auto document = QJsonDocument::fromJson(probe).object();
    const auto format = document["format"].toObject();
    found.duration = format["duration"].toString().toDouble();
    found.start = format["start_time"].toString().toDouble();
    const auto streams = document["streams"].toArray();
    for (const auto &entry : streams) {
        const auto stream = entry.toObject(), tags = stream["tags"].toObject(), marks = stream["disposition"].toObject();
        const auto type = stream["codec_type"].toString();
        if (type == "video" && !marks["attached_pic"].toInt()) found.hasVideo = true;
        const bool sound = type == "audio";
        if (!sound && type != "subtitle") continue;
        auto &list = sound ? found.audio : found.subtitles;
        const int id = int(list.size()) + 1, index = stream["index"].toInt(-1);
        const auto codec = stream["codec_name"].toString(), title = tags["title"].toString(), language = tags["language"].toString();
        auto key = PlaybackStore::trackKey(sound, id, index, codec, title, language);
        // Playback can name the same stream a little differently.
        const auto &saved = sound ? record.audioKey : record.subtitleKey;
        if (saved.startsWith(QString("embedded:%1:").arg(index))) key = saved;
        const auto label = title.isEmpty() ? QCoreApplication::translate("Playback", "Track %1").arg(id) : title;
        list.append(QVariantMap{{"trackId", id}, {"stream", index}, {"external", QString()}, {"codec", codec}, {"title", title},
            {"lang", language}, {"key", key}, {"label", language.isEmpty() ? label : label + QStringLiteral(" · ") + language},
            {"default", marks["default"].toInt() != 0}, {"forced", marks["forced"].toInt() != 0}, {"commentary", marks["comment"].toInt() != 0},
            {"hearing-impaired", marks["hearing_impaired"].toInt() != 0}, {"visual-impaired", marks["visual_impaired"].toInt() != 0},
            {"selected", false}});
    }
    if (!found.hasVideo) return found;
    found.addOutside(video, record);
    const int audio = TrackPreferences::preferred(true, found.audio, record.audioKey);
    select(found.audio, audio > 0 ? audio : byDefault(found.audio));
    select(found.subtitles, TrackPreferences::preferred(false, found.subtitles, record.subtitleKey));
    return found;
}

void VideoTracks::addOutside(const QString &video, const PlaybackRecord &record) {
    // If the video is a link, playback finds the ones next to the file it leads to.
    const auto real = behindLink(video);
    for (const auto &file : beside(real)) add(file, real, record);
    if (real != video) for (const auto &file : beside(video)) add(file, video, record);
    const auto generated = record.generatedSubtitles();
    for (const auto &file : record.externalSubtitles) {
        const auto made = std::find_if(generated.begin(), generated.end(), [&](const auto &track) { return track.path == file; });
        if (QFileInfo(file).isFile() && (made == generated.end() || (made->current(video) && !made->read(file).isEmpty())))
            add(file, video, record);
    }
}

QStringList VideoTracks::beside(const QString &video) {
    // The ones playback finds. Player can't translate all of them.
    static const auto suffixes = QStringLiteral("ass idx lrc pgs rt sbv scc smi srt ssa sub sup utf utf-8 utf8 vtt").split(' ');
    const QFileInfo info(video);
    const auto name = plain(info.completeBaseName());
    const auto files = info.absoluteDir().entryInfoList(QDir::Files, QDir::Name);
    QStringList exact, others, videos;
    for (const auto &file : files)
        if (mediaSuffixes().contains(file.suffix().toLower())) videos << plain(file.completeBaseName());
    for (const auto &file : files) {
        const auto base = plain(file.completeBaseName());
        if (!suffixes.contains(file.suffix().toLower()) || !base.contains(name, Qt::CaseInsensitive)) continue;
        // The subtitles of "Episode 10" have "Episode 1" in their name too.
        if (std::any_of(videos.cbegin(), videos.cend(), [&](const QString &other) {
            return other.size() > name.size() && base.contains(other, Qt::CaseInsensitive);
        })) continue;
        (base.compare(name, Qt::CaseInsensitive) == 0 ? exact : others) << file.absoluteFilePath();
    }
    return exact + others;
}

void VideoTracks::add(const QString &subtitle, const QString &video, const PlaybackRecord &record) {
    const auto key = PlaybackStore::trackKey(false, 0, -1, {}, {}, {}, subtitle);
    auto fields = describe(subtitle, video);
    for (const auto &made : record.generatedSubtitles()) {
        if (QFileInfo(made.path) != QFileInfo(subtitle)) continue;
        fields = {{"title", made.title()}, {"lang", made.language}, {"generated", true}};
        if (!made.translatedFrom.isEmpty()) fields["translationId"] = made.id;
        if (!made.parts.isEmpty()) fields["mixed"] = true;
        break;
    }
    const auto title = fields["title"].toString();
    fields.insert(QVariantMap{{"trackId", int(subtitles.size()) + 1}, {"stream", 0}, {"external", subtitle},
        {"codec", codecOf(subtitle)}, {"key", key}, {"label", title.isEmpty() ? QFileInfo(subtitle).fileName() : title}, {"selected", false}});
    for (auto &entry : subtitles) {
        const auto known = entry.toMap();
        if (known["key"] != key) continue;
        fields["trackId"] = known["trackId"];
        fields["selected"] = known["selected"];
        entry = fields;
        return;
    }
    subtitles.append(fields);
}

bool VideoTracks::has(const QString &subtitle) const {
    return std::any_of(subtitles.cbegin(), subtitles.cend(), [&](const QVariant &entry) { return samePath(entry.toMap()["external"].toString(), subtitle); });
}

void VideoTracks::read(QObject *owner, MediaProcess *&slot, DriveQuestion &asking, const QString &video, const PlaybackRecord &record, Done done) {
    MediaExtraction::run(owner, slot, "ffprobe", probeArguments(video), [&asking, video, record, done](const QByteArray &probe) {
        asking.ask([probe, video, record] { return parse(probe, video, record); }, done);
    });
}
