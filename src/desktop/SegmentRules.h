#pragma once
#include "FingerprintMatch.h"

namespace EpisodeAudio {
// Reused background music rarely lasts 20 seconds, so only shorter segments need the stricter checks.
constexpr double shortest = 10, longEnough = 20;
constexpr double samePlace = .3, closeMatch = 3;
// How many of the nearest episodes decide about a segment, and how far away they can be.
constexpr int nearest = 10, farthest = 25;
// Where a file sits in its show. Only skippable segments use this. History, the
// next episode and the show lookup have their own rules.
struct Episode {
    QString show;
    int season = 1, number = -1; // -1 when the name has no clear number.
    bool known() const { return number >= 0; }
    bool operator==(const Episode &o) const { return show == o.show && season == o.season && number == o.number; }
};
// folder holds the names of the videos next to the file.
Episode episodeOf(const QString &path, const QStringList &folder);

// Files of one show sort by this. Without a number, they come last.
int distance(const Episode &a, const Episode &b);
Kind kindOf(Span segment, double duration);
// Puts an end to segments that overlap. They come in order. The sound can let two that follow each other share a few
// seconds, but one ends where the next one starts, so a cut decides where that is.
void separate(QList<Segment> &segments);
// What the segments next to one leave it, by their sound, so it never grows into them. They come in order.
Span roomFor(const QList<Span> &segments, int which);
// The start and the end of a file are cuts too. Fingerprints find an edge up to a few seconds off, so one this close to
// them is there. In 14 shows, 193 segments started at 2.3 seconds or before, and no other one before 8 seconds. After
// the four that stopped this close to the end, only the logo of a studio was left.
inline std::optional<double> fileEdge(double time, double duration) {
    constexpr double close = 2.5;
    if (time < close) return 0;
    return duration-time < close ? std::optional(duration) : std::nullopt;
}

// Another file the segment was looked for in. Files that couldn't be read have no vote.
struct Vote {
    QString path;
    Episode episode;
    bool present = false;
    bool strong = false; // Near-perfect and at least 28 seconds long.
    double bits = 32;    // Average difference between the fingerprints, of 32.
    double shift = 1;    // How far apart the starts are, as a share of each length.
};
// Whether enough other episodes have the segment to show it. seconds is how long the theme is. One episode can have
// a little less of it, with speech over an edge, and that makes it no other kind of segment.
bool accepted(const QString &path, const Episode &episode, Kind kind, double seconds, const QList<Vote> &votes);
}
