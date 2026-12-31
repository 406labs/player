#pragma once
#include <QByteArray>
#include <QIODevice>
#include <QList>
#include <QString>
#include <functional>
#include <optional>

// Reads the text subtitles of an MKV file through its index, which is a small part of the file. FFmpeg would read all of it.
// The file can be cut off, damaged or made to do harm, so nothing in it is taken on trust.
namespace MatroskaText {
struct Cue {
    // In seconds of playback.
    double start = 0, end = 0;
    QByteArray text;
};
struct Track {
    // As FFmpeg counts and names them.
    int stream = -1;
    QString codec, title, language;
    QList<Cue> cues;
};
// Every track with text, or nothing if the index doesn't lead to all of it. Reading the whole file is the way then.
// It asks before each step whether to stop, and says what part of the lines it has.
std::optional<QList<Track>> read(QIODevice &file, const std::function<bool(double part)> &stopped = [](double) { return false; });
}
