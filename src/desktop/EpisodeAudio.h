#pragma once
#include <QList>
#include <QPair>
#include <QStringList>
#include <atomic>
#include <functional>

namespace EpisodeAudio {
using Words = QList<quint32>;
using Span = QPair<double, double>;
enum class Kind { Intro, Break, Outro };
struct Segment {
    Span span;
    Kind kind = Kind::Intro;
    double offerStart = 0; // Where the button appears.
    bool automatic = false; // Sure enough to skip without asking.
    // Whether an edge is a cut in the picture, exact to the frame. Otherwise it's from the sound and moves with it.
    bool startCut = false, endCut = false;
};
struct Track {
    int stream = -1, ordinal = 0, count = 1;
    QString language;
};
QString dismissalKey(const QString &path);
// Finds everything the episode shares with others, in order.
// start is the timestamp playback counts this file from, as mpv reports it. progress gets what is known
// so far. A short segment is only in it once no episode that is still to be read could speak against it.
QList<Segment> analyze(const QString &path, Track track, double duration, const QStringList &files,
                       const QString &cache, const std::atomic_uint &generation, unsigned request, double start = 0,
                       const std::function<void(const QList<Segment> &)> &progress = {});
// Copies what earlier versions saved, and leaves theirs as it is for going back to them.
void convert(const QString &older, const QString &cache);
// Removes the least recently used data and returns what is left. older goes first, then fingerprints, then
// themes. A theme also records which episodes don't have it, so it has to outlive their fingerprints.
qint64 trim(const QString &cache, qint64 limit, const QString &older = {});
}
