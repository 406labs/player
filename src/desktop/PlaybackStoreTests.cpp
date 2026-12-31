#include "PlaybackStore.h"
#include "Volumes.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <limits>
#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
#include <sys/stat.h>
#include <sys/xattr.h>
#endif

#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

static QString digest(const QString &path) {
    return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
}

static bool write(const QString &path, const QByteArray &contents) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(contents) == contents.size();
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    app.setOrganizationName("PlayerStoreTests");
    app.setApplicationName("Temporary");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    qunsetenv("PLAYER_QT_IMPORT_PLAYBACK");

    PlaybackStore store;
    {
        const auto media = dir.filePath("generation.mkv");
        const auto srt = dir.filePath("cached.srt");
        const auto copy = dir.filePath("beside.srt");
        const QByteArray data("1\n00:00:00,100 --> 00:00:00,600\nHello.\n\n");
        CHECK(write(media, "video") && write(srt, data) && write(copy, data));
        auto playing = store.load(media);
        GeneratedSubtitle track;
        track.id = digest("recipe");
        track.source = GeneratedSubtitle::fingerprint(media, {});
        track.language = "ja";
        track.path = track.cache = srt;
        track.sha = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
        CHECK(track.current(media) && track.read(srt) == data);
        playing.rememberGenerated(track);
        playing.subtitleKey = "external:" + srt;
        playing.setSubtitleTiming(playing.subtitleKey, {.375, 1.004, {{4.2, .6}}});
        track.path = copy;
        playing.rememberGenerated(track);
        playing.rememberGenerated(track);
        CHECK(playing.externalSubtitles == QStringList{copy} && playing.subtitleKey == "external:" + copy);
        CHECK(store.save(media, playing));
        const auto opened = store.load(media);
        const auto saved = opened.generatedSubtitles().value(track.id);
        CHECK(saved.current(media) && saved.path == copy && saved.language == "ja" && saved.read(copy) == data);
        const auto timing = opened.subtitleTiming("external:" + copy);
        CHECK(timing.offset == .375 && timing.rate == 1.004 && timing.shift(5) == .6);
        CHECK(write(srt, "damaged") && saved.read(srt).isEmpty());
        CHECK(write(media, "different video") && !saved.current(media));
        playing.subtitleKey = "off";
        track.path = srt;
        playing.rememberGenerated(track);
        CHECK(playing.subtitleKey == "off");
        // A track whose copy is gone uses the cache, unless another copy was saved while the drive was asked about it.
        track.path = copy;
        playing.rememberGenerated(track);
        const auto asked = track;
        track.path = dir.filePath("anew.srt");
        playing.rememberGenerated(track);
        playing.useCache(asked);
        CHECK(playing.generatedSubtitles().value(track.id).path == track.path && playing.externalSubtitles == QStringList{track.path});
        playing.useCache(track);
        CHECK(playing.generatedSubtitles().value(track.id).path == srt && playing.externalSubtitles == QStringList{srt});
        QSettings().clear();
    }
    {
        // Drawings in styled subtitles are shapes, not words, and dialogue after one stays.
        const QByteArray ass = "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
            "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,{\\p1}m 0 0 l 80 0 80 20 0 20{\\p0}Wait for me.\n"
            "Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,{\\an8\\p2}m 0 0 l 10 0 10 10\n"
            "Dialogue: 0,0:00:05.00,0:00:06.00,Default,,0,0,0,,{\\i1}Come{\\i0} back\\Nsoon\n";
        const auto cues = SubtitleTiming::parseSrt(SubtitleTiming::styledSource(ass, nullptr));
        CHECK(cues.size() == 2 && cues[0].text.trimmed() == "Wait for me." && cues[0].start == 1);
        CHECK(cues[1].text.trimmed() == "Come back\nsoon" && cues[1].start == 5);
    }
    CHECK(!PlaybackStore::canRoundTrip("{"));
    CHECK(PlaybackStore::canRoundTrip(R"({"version":1,"position":4.1,"duration":20,"externalSubtitles":[],
        "syncByTrack":{"a":{"offset":0.3,"rate":1,"shifts":[{"start":2.5,"offset":0.2}]}},"future":{"k":1}})"));
    PlaybackRecord record;
    record.updateProgress(47.9, 100);
    record.updateProgress(.5, 100);
    record.updateProgress(0, 0);
    record.updateProgress(std::numeric_limits<double>::quiet_NaN(), 100);
    CHECK(record.percent() == 47 && record.resumePosition() == 47.9);
    record.updateProgress(.5, 10);
    CHECK(record.resumePosition() == 0 && record.percent() == 5);
    record.updateProgress(1, 10);
    CHECK(record.resumePosition() == 1);
    record.updateProgress(95, 100);
    CHECK(record.watched() && record.resumePosition() == 0);

    // Whole files: the time a song's last sound leaves mpv at 4x, a picture that stops 11 s before the stated length
    // of an episode, and lengths that are unknown or too short.
    CHECK(!endedEarly(28.8, 30) && !endedEarly(1391, 1402) && !endedEarly(12, 0) && !endedEarly(31, 30));
    CHECK(!endedEarly(std::numeric_limits<double>::quiet_NaN(), 100) && !endedEarly(12, std::numeric_limits<double>::quiet_NaN()));
    // At least 5 seconds and 2% are missing. What ends early never counts as watched, and continues where it ended.
    CHECK(!endedEarly(29, 34) && endedEarly(28.9, 34) && !endedEarly(7056, 7200) && endedEarly(7055, 7200) && endedEarly(13.5, 34));
    for (const double length : {6., 34., 1402., 7200.}) {
        const double furthest = length - std::max(5., length * .02) - .01;
        record.updateProgress(furthest, length);
        CHECK(endedEarly(furthest, length) && !record.watched() && (furthest < 1 || record.resumePosition() == furthest));
        CHECK(earliestEnd(length) > furthest && !endedEarly(earliestEnd(length), length));
    }

    // Who speaks what in a transcript, and what it's called.
    GeneratedSubtitle spoken;
    spoken.language = "en";
    CHECK(spoken.title() == "English · Transcribed" && spoken.languages() == QStringList{"en"} && spoken.languageAt(0, 1000) == "en");
    spoken.parts = {{1000, 3000, "es"}, {3000, 4000, "ja"}, {9000, 9500, "es"}};
    CHECK(spoken.languages() == QStringList({"en", "es", "ja"}) && spoken.languageAt(1000, 3000) == "es" && spoken.languageAt(4000, 9000) == "en");
    CHECK(spoken.languageAt(400, 1500) == "en" && spoken.languageAt(600, 1500) == "es" && spoken.languageAt(2500, 3900) == "ja");
    CHECK(spoken.title() == "English · Transcribed");
    spoken.others = {"es"};
    CHECK(spoken.title() == "English and Spanish · Transcribed");
    spoken.others = {"ja", "es"};
    spoken.enhanced = true;
    CHECK(spoken.title() == "English, Japanese and Spanish · Transcribed with extra pass");
    CHECK(GeneratedSubtitle::unpack({}).isEmpty() && GeneratedSubtitle::unpack(GeneratedSubtitle::pack(spoken.parts)).size() == 3);

    const auto media = dir.filePath("Episode.mkv");
    const auto other = dir.filePath("Other.mkv");
    CHECK(write(media, "fixture") && write(other, "fixture"));
    const auto json = dir.filePath(digest(media) + ".json");
    const QByteArray swift = R"({
        "version":1,"position":42,"duration":100,"subtitleKey":"English",
        "externalSubtitles":["/tmp/test.srt"],"futureField":true,
        "syncByTrack":{"English":{"offset":-1.25,"rate":1.001,"shifts":[{"start":90,"offset":-1}]}},
        "bookmarks":[{"time":12},{"time":-4},{"time":6,"label":"A"},{"time":6.03}]
    })";
    CHECK(write(json, swift));
    CHECK(store.load(media).position == 0);
    CHECK(qputenv("PLAYER_QT_IMPORT_PLAYBACK", dir.path().toUtf8()));
    CHECK(write(json, QByteArray(swift).replace("1.001", "-2")));
    CHECK(store.load(media).position == 0);
    CHECK(write(json, swift));
    record = store.load(media);
    CHECK(record.resumePosition() == 42 && record.subtitleKey == "English" && record.audioKey.isEmpty());
    CHECK(record.externalSubtitles == QStringList{"/tmp/test.srt"});
    CHECK(record.delay(false, "English") == -1.25 && record.subtitleRate("English") == 1.001);
    CHECK(record.bookmarks.size() == 2 && record.bookmarks.first().toMap().value("label") == "A");

    record.audioKey = PlaybackStore::trackKey(true, 1, 4, "aac", "Main", "en");
    CHECK(record.audioKey == QStringLiteral("embedded:4:aac:Main \u00b7 en"));
    CHECK(PlaybackStore::trackKey(false, 3, -1, "srt", {}, {}) == "embedded:3:srt:Subtitle 3");
    record.subtitleKey = "off";
    record.aspectRatio = "1.85:1";
    record.setDelay(true, record.audioKey, .2);
    record.setDelay(true, "Spanish", -.1);
    record.setDelay(false, "English", 2);
    record.updateProgress(95, 100);
    CHECK(store.save(media, record));
    CHECK(store.load(media).watched());
    QFile original(json);
    CHECK(original.open(QIODevice::ReadOnly) && original.readAll() == swift);
    QSettings settings;
    CHECK(settings.allKeys().size() == 1);
    const auto saved = QJsonDocument::fromJson(settings.value(settings.allKeys().first()).toByteArray()).object();
    CHECK(saved.value("futureField").toBool());
    // Without a second subtitle nothing new is saved.
    CHECK(!saved.contains("secondSubtitleKey"));
    CHECK(saved.value("syncByTrack").toObject().value("English").toObject().value("shifts").toArray().size() == 1);

    const auto moved = dir.filePath("Renamed.mkv");
    CHECK(QFile::rename(media, moved));
    auto restored = store.load(moved);
    CHECK(restored.watched() && restored.resumePosition() == 0 && restored.duration == 100);
    CHECK(restored.audioKey == record.audioKey && restored.subtitleKey == "off");
    CHECK(restored.secondSubtitleKey.isEmpty());
    {
        // The second subtitle has its own saved key and its own timing.
        auto second = restored;
        second.secondSubtitleKey = "embedded:3:subrip:spa";
        second.setSubtitleTiming(second.secondSubtitleKey, {-2, 1, {}});
        CHECK(store.save(moved, second));
        const auto reopened = store.load(moved);
        CHECK(reopened.secondSubtitleKey == "embedded:3:subrip:spa" && reopened.subtitleKey == "off");
        CHECK(reopened.subtitleTiming("embedded:3:subrip:spa").offset == -2 && reopened.delay(false, "English") == 2);
        // A second subtitle that can't be read drops only itself, never the position, bookmarks or timing.
        {
            QSettings raw;
            const auto storage = raw.allKeys().first();
            auto json = QJsonDocument::fromJson(raw.value(storage).toByteArray()).object();
            json.insert("secondSubtitleKey", 4);
            raw.setValue(storage, QJsonDocument(json).toJson(QJsonDocument::Compact));
            auto damaged = store.load(moved);
            CHECK(damaged.secondSubtitleKey.isEmpty() && damaged.duration == 100 && damaged.subtitleKey == "off");
            CHECK(damaged.delay(false, "English") == 2 && damaged.subtitleTiming("embedded:3:subrip:spa").offset == -2);
            CHECK(store.save(moved, damaged));
            const auto again = store.load(moved);
            CHECK(again.duration == 100 && again.delay(true, record.audioKey) == .2 && again.secondSubtitleKey.isEmpty());
            CHECK(!QJsonDocument::fromJson(QSettings().value(storage).toByteArray()).object().contains("secondSubtitleKey"));
        }
        CHECK(PlaybackStore::canRoundTrip(R"({"version":1,"position":4.1,"duration":20,"externalSubtitles":[],
            "syncByTrack":{},"secondSubtitleKey":"off"})"));
        CHECK(store.save(moved, restored));
    }
    CHECK(restored.aspectRatio == "1.85:1" && store.load(other).aspectRatio.isEmpty());
    restored.aspectRatio.clear();
    CHECK(restored.delay(true, record.audioKey) == .2 && restored.delay(true, "Spanish") == -.1);
    CHECK(restored.delay(false, "English") == 2 && restored.subtitleRate("English") == 1.001);
    auto timing = restored.subtitleTiming("English");
    CHECK(timing.shift(89) == 0 && timing.shift(90) == -1);
    CHECK(timing.videoTime(92, 89) == 92 * 1.001 + 2);
    timing.shiftFollowing(90, 1.);
    CHECK(timing.shifts.isEmpty());
    timing.shiftFollowing(45, 2.);
    CHECK(!timing.match(12, 14, 12.5, 15));
    CHECK(timing.match(10, 12, 110, 115));
    CHECK(timing.rate == 1.01 && timing.videoTime(110, 110) == 115);
    restored.setSubtitleTiming("Spanish", timing);
    CHECK(store.save(moved, restored));
    CHECK(store.load(moved).aspectRatio.isEmpty());
    CHECK(store.load(moved).subtitleTiming("Spanish").videoTime(110, 110) == 115);
    CHECK(store.load(moved).subtitleTiming("English").shift(90) == -1);
    const QByteArray raw = "1\r\n00:00:01,000 --> 00:00:05,000\r\n<i>First</i>\r\n\r\n"
                           "2\r\n00:00:03,400 --> 00:00:08,000\r\nSecond\r\n";
    SubtitleTiming cut;
    cut.shiftFollowing(3, 2);
    CHECK(cut.retimeSrt(raw, 2, 6) == "1\n00:00:00,000 --> 00:00:03,000\n<i>First</i>\n\n"
                                      "2\n00:00:03,400 --> 00:00:04,000\nSecond\n\n");
    CHECK(cut.retimeSrt(raw, 11, 15).isEmpty());
    CHECK(cut.retimeSrt("invalid", 1, 3).isEmpty());
    const QByteArray header = "[Script Info]\nPlayResY: 1080\n\n[V4+ Styles]\n"
                              "Style: Default,Verdana,55,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n"
                              "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n";
    const QByteArray script = header + "Dialogue: 0,0:00:01.00,0:00:05.00,Default,,0,0,0,,{\\an8}First, with a comma\r\n"
                                       "Dialogue: 0,0:00:03.40,0:00:08.00,Default,,0,0,0,,{\\fad(200,300)}Second\r\n"
                                       "Dialogue: 0,0:00:20.00,0:00:21.00,Default,,0,0,0,,Outside\r\n";
    CHECK(cut.retimeAss(script, 2, 6) == header + "Dialogue: 0,0:00:00.00,0:00:03.00,Default,,0,0,0,,{\\an8}First, with a comma\n"
                                                  "Dialogue: 0,0:00:03.40,0:00:04.00,Default,,0,0,0,,{\\fad(200,300)}Second\n");
    CHECK(cut.retimeAss(script, 11, 15).isEmpty());
    SubtitleTiming slow;
    slow.rate = 2;
    CHECK(slow.retimeAss(script, 6, 16).contains("Dialogue: 0,0:00:00.80,0:00:10.00,Default,,0,0,0,,{\\fad(400,600)}Second"));
    const QByteArray stamp = "1\r\n00:00:01,000 --> 00:00:02,000\r\n";
    const auto legacy = stamp + "\x93\xBFQu\xE9 tal?\x94 \x95 ma\xF1" "ana\r\n";
    const auto decoded = SubtitleTiming::parseSrt(legacy);
    CHECK(decoded.size() == 1 && decoded.first().text == QStringLiteral("“¿Qué tal?” • mañana"));
    CHECK(cut.retimeSrt(legacy, 0, 3).contains(decoded.first().text.toUtf8()));
    const auto unicode = SubtitleTiming::parseSrt(stamp + QStringLiteral("東京 • mañana").toUtf8());
    CHECK(unicode.size() == 1 && unicode.first().text == QStringLiteral("東京 • mañana"));
    CHECK(SubtitleTiming::isSrtSidecar({{"external", "Episode.srt"}, {"codec", "subrip"}}));
    CHECK(!SubtitleTiming::isSrtSidecar({{"codec", "subrip"}}));
    CHECK(!SubtitleTiming::isSrtSidecar({{"external", "Episode.ass"}, {"codec", "ass"}}));
    CHECK(restored.bookmarks == record.bookmarks && restored.externalSubtitles == record.externalSubtitles);
    CHECK(store.load(other).percent() == 0);
    settings.setValue("resume/" + digest(other), 12.);
    CHECK(store.load(other).resumePosition() == 12);

#if defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    const auto path = QFile::encodeName(other);
#ifdef Q_OS_MACOS
    CHECK(setxattr(path.constData(), "com.carlos.player.playback", swift.constData(), swift.size(), 0, 0) == 0);
    CHECK(store.load(other).resumePosition() == 42);
    const auto current = QByteArray(swift).replace("42", "17");
    CHECK(setxattr(path.constData(), "com.406labs.player.playback", current.constData(), current.size(), 0, 0) == 0);
    CHECK(store.load(other).resumePosition() == 17);
#else
    if (setxattr(path.constData(), "user.406labs.player.playback", swift.constData(), swift.size(), 0) == 0)
        CHECK(store.load(other).resumePosition() == 42);
#endif
    qunsetenv("PLAYER_QT_IMPORT_PLAYBACK");
    CHECK(store.load(other).resumePosition() == 12);

    // Earlier versions keyed records by device number, which can change each
    // time a drive or share is mounted. Read those and save under the volume.
    const auto earlier = dir.filePath("Earlier.mkv");
    CHECK(write(earlier, "fixture"));
    struct stat info{};
    CHECK(::stat(QFile::encodeName(earlier).constData(), &info) == 0);
    const auto birth = QFileInfo(earlier).birthTime();
    const auto earlierKey = "playback/" + digest(QString("unix:%1:%2:%3").arg(info.st_dev).arg(info.st_ino)
                                                     .arg(birth.isValid() ? birth.toMSecsSinceEpoch() : 0));
    settings.setValue(earlierKey, R"({"version":1,"position":30,"duration":100,"externalSubtitles":[],"syncByTrack":{}})");
    auto upgraded = store.load(earlier);
    CHECK(upgraded.resumePosition() == 30);
    CHECK(store.save(earlier, upgraded) && store.load(earlier).resumePosition() == 30);
    CHECK(settings.contains(earlierKey) == stableVolumeId(earlier).isEmpty());
#endif
    return 0;
}
