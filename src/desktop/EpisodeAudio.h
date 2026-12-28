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
    double offerStart = -1; // May precede the first fingerprint midpoint.
};
struct Result {
    Span opening, ending;
    double offerStart = -1; // The opening's.
    // Everything the episode shares with others, in order. The two above come from these.
    QList<Segment> segments;
};
struct Track {
    int stream = -1, ordinal = 0, count = 1;
    QString language;
};
QString dismissalKey(const QString &path);
// start is the timestamp playback counts this file from, as mpv reports it. progress gets what is known
// so far, except for short segments, which need every nearby episode first.
Result analyze(const QString &path, Track track, double duration, const QStringList &files,
               const QString &cache, const std::atomic_uint &generation, unsigned request, double start = 0,
               const std::function<void(const Result &)> &progress = {});
// Copies what earlier versions saved, and leaves theirs as it is for going back to them.
void convert(const QString &older, const QString &cache);
// Removes the least recently used data and returns what is left. older goes first, then fingerprints, then
// themes. A theme also records which episodes don't have it, so it has to outlive their fingerprints.
qint64 trim(const QString &cache, qint64 limit, const QString &older = {});
}
