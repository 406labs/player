#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QVariantList>
#include <functional>
#include <optional>

struct SubtitleCue {
    double start, end;
    QString text;
};

struct SubtitleTiming {
    double offset = 0, rate = 1;
    QMap<double,double> shifts;
    bool operator==(const SubtitleTiming &other) const { return offset == other.offset && rate == other.rate && shifts == other.shifts; }
    double shift(double cueStart) const;
    double videoTime(double subtitleTime, double cueStart) const;
    void shiftFollowing(double start, double delta);
    bool match(double firstCue, double firstVideo, double secondCue, double secondVideo);
    static bool isSrtSidecar(const QVariantMap &track);
    static QByteArray styledSource(const QByteArray &ass, const SubtitleTiming *timing);
    static QList<SubtitleCue> parseSrt(const QByteArray &source);
    // The text of a subtitle file, also one in an older encoding.
    static QString decoded(const QByteArray &source);
    QByteArray renderSrt(const QList<SubtitleCue> &cues, double start = 0, double end = 360000000) const;
    QByteArray retimeSrt(const QByteArray &source, double start, double end) const;
    // Keeps the script's styles and override tags. Lines are cut to the range and start at zero.
    QByteArray retimeAss(const QByteArray &source, double start, double end) const;
    // ASS effect times are relative to the dialogue, so they stretch with the rate.
    static QString scaleEffects(const QString &text, double rate);
};

// All but the title and the ways to load it ask the drive.
struct GeneratedSubtitle {
    QString id, source, externalAudio, detection, language, path, cache;
    // The languages it's named after besides its main one, the most dialogue first.
    QStringList others = {};
    // Where people speak another language than the main one, in milliseconds.
    struct Part { int start, end; QString language; };
    QList<Part> parts = {};
    QByteArray sha;
    bool enhanced = false, warning = false;
    QString translatedFrom;
    // Every language in it. The main one comes first.
    QStringList languages() const;
    // What's spoken for most of this time, in milliseconds.
    QString languageAt(int start, int end) const;
    static QJsonArray pack(const QList<Part> &parts);
    static QList<Part> unpack(const QJsonArray &parts);
    // What the subtitle picker calls it, such as "Japanese · Transcribed".
    QString title() const;
    static QString fingerprint(const QString &video, const QString &externalAudio);
    bool current(const QString &video) const;
    QByteArray read(const QString &file) const;
    // Whether the file is there and still belongs to this video.
    bool usable(const QString &video) const { return current(video) && !read(path).isEmpty(); }
    QString writeCopy(const QString &folder, const QString &media, const QByteArray &srt) const;
    // A copy with the video's name in a folder. Nothing if the video or the subtitles changed, and without a path if it
    // couldn't be saved.
    std::optional<GeneratedSubtitle> copyTo(const QString &folder, const QString &media) const;

    // Loads it into the player, and then says whether that worked.
    using Attached = std::function<void(bool)>;
    using Attach = std::function<void(const GeneratedSubtitle &, bool select, const Attached &)>;
};

// Whether a file that ended here is missing its rest, as when a download stopped or a drive was unplugged. A whole file
// can also end a little before its stated length, and further when a subtitle line runs past the picture and the sound.
bool endedEarly(double seconds, double length);
// The first place where an end isn't early.
double earliestEnd(double length);

struct PlaybackRecord {
    double position = 0;
    double duration = 0;
    QString audioKey, subtitleKey, aspectRatio;
    // The subtitle track shown at the top as well, or "off" once the viewer turned it off.
    QString secondSubtitleKey;
    QStringList externalSubtitles;
    QVariantList bookmarks;

    QMap<QString, GeneratedSubtitle> generatedSubtitles() const;
    void rememberGenerated(const GeneratedSubtitle &track);
    // For a track whose copy is gone. One that was saved anew since then keeps its place.
    void useCache(const GeneratedSubtitle &track);

    void updateProgress(double seconds, double length);
    double resumePosition() const;
    int percent() const;
    bool watched() const { return percent() == 100; }
    bool hasSavedData() const { return !data.isEmpty(); }

    double delay(bool audio, const QString &key) const;
    void setDelay(bool audio, const QString &key, double seconds);
    double subtitleRate(const QString &key) const;
    SubtitleTiming subtitleTiming(const QString &key) const;
    // For a track inside the file whose key isn't from playback, which can name it a little differently.
    SubtitleTiming embeddedTiming(int stream) const;
    void setSubtitleTiming(const QString &key, const SubtitleTiming &value);

private:
    friend class PlaybackStore;
    QJsonObject data;
    QString loadedPath, storageKey, earlierKey;
    double legacyResume = 0;
};

// Stateless. Each caller (including history workers) uses its own QSettings instance.
class PlaybackStore {
public:
    PlaybackRecord load(const QString &file) const;
    bool save(const QString &file, const PlaybackRecord &record) const;
    // A loaded record as it was saved last. Doesn't ask the file's drive, so it's for a record that another thread loaded,
    // which can have changed before it arrives.
    PlaybackRecord latest(const PlaybackRecord &record) const;
    static bool canRoundTrip(const QByteArray &bytes);
    // A digest of the file's current identity, which survives renames and same-volume moves.
    static QString identity(const QString &file);
    static QString trackKey(bool audio, int id, int ffIndex, const QString &codec,
                            const QString &title, const QString &language,
                            const QString &externalFile = {});
private:
    static void populate(PlaybackRecord &record, const QJsonObject &data);
    static QByteArray encode(const PlaybackRecord &record);
};
