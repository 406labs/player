#pragma once
#include "LineMatch.h"
#include "PlaybackStore.h"
#include <QMutex>
#include <QSet>
#include <functional>
#include <optional>

// What is said in a video, from all of its subtitles, to find a line in it later.
namespace EpisodeText {
struct Track {
    QString key, language;
    // The stream in the video, or -1 for a file of its own.
    int stream = -1;
    // At the subtitles' own times, before anyone corrected them.
    LineMatch::Lines lines;
};
using Text = QList<Track>;

// The video and its subtitle files as they are now.
struct Source {
    QString video;
    // Different as soon as one of the files is. Empty if the video isn't there.
    QByteArray stamp;
    // Its drive isn't connected, so only the text that was saved is left.
    bool away = false;
    QVariantList outside;
    PlaybackRecord record;
    SubtitleTiming timing(const Track &track) const;
};

// The next two wait for the drive, so they're for another thread.
Source look(const QString &video);
Source away(const QString &video);
enum class Outcome { Read, Failed, Silent, Stopped };
// What it may do next. It's asked again and again while the drive answers.
enum class Turn { Go, Wait, Stop };
using Ask = std::function<Turn()>;
// Whether it goes on, once it doesn't have to wait any more.
bool goesOn(const Ask &ask);
// A file without an index for its text can take a minute on a slow drive, so it says how much of the video it has read.
using Progress = std::function<void(double part)>;
Outcome read(const Source &source, Text &text, const Ask &ask, const Progress &progress = [](double) {});

// Sorted lines without markup, drawings and repetitions.
LineMatch::Lines lines(QList<SubtitleCue> cues);
QList<SubtitleCue> parseAss(const QByteArray &source);

// The text that was read before. Works in every thread.
class Shelf {
public:
    // Without a folder, nothing is saved. The size is for all of it together.
    explicit Shelf(const QString &folder, qint64 limit = 50'000'000);
    // Nothing if it's from other files than these. Nobody can tell while they're away.
    std::optional<Text> load(const Source &source) const;
    void save(const Source &source, const Text &text) const;
    // The videos of a folder with text, by name.
    QStringList names(const QString &folder) const;
    // The text belongs to History. It goes with a video that is removed there, and with the last one of a folder
    // the text of the whole folder goes.
    void keep(const QStringList &history);
    // Removes what wasn't used for the longest time until the rest fits.
    void trim() const;
private:
    QString path(const QString &video) const;
    const QString folder;
    const qint64 limit;
    mutable QMutex lock;
    std::optional<QSet<QString>> videos;
    QSet<QString> folders;
};
}
