#pragma once
#include "FingerprintMatch.h"

namespace EpisodeAudio {
// The picture for a few seconds, small enough to save for every episode.
struct View {
    static constexpr int columns = 16, rows = 9, size = columns*rows;
    struct Cut { double time = 0, amount = 0; }; // How much each pixel changed on average, of 255.
    Span span;
    QList<Cut> cuts;
    QList<double> times; // In order, or searching them fails.
    QByteArray frames;   // In gray, one for each time.
    // Only two frames a second and those beside a cut. That's enough for comparing another episode with it.
    View brief() const;
    // Together with one of the same file that overlaps it.
    View joined(const View &other) const;
};
// The frames are in gray, and three times as wide and as high.
constexpr int viewScale = 3;
View viewOf(Span span, const QList<double> &times, const QByteArray &frames);

// How far around the edge of a segment its picture is read, and how much of that comparing it needs. The same edge
// can be a little off in another episode, so more is read.
constexpr double viewed = 8;
inline Span needed(double edge, bool start) { return start ? Span{edge-5,edge+6} : Span{edge-6,edge+4}; }

// The same edge in another episode, which has everything this many seconds later. Its file is duration long.
struct Reference { View view; double later = 0, duration = 1e9; };
// Lines up the pictures inside the segment. Nothing when they aren't the same.
std::optional<Reference> linedUp(const View &mine, View other, double edge, bool start, double later);
// The cuts from this much before to this much after the sound's edge are possible. Further out, more has to fit.
constexpr double early = 3.5, late = 2.2;
// The version of these rules. Raise it by one with every change that can find a better time for a start or an end: in this
// file, in exact() of EpisodeAudio.cpp, or in which segments are found by their sound. Player then looks once more at the
// saved edges where the picture hadn't decided, the next time their episode is opened. 1.13.0 and before saved none, or 0.
constexpr int edgeRules = 1;
// The cut where a segment starts or ends. edge is where it does by its sound, which can miss it by up to 6 seconds.
// Nothing when no cut is clear. room is what the segments next to it leave, and duration how long the file is.
std::optional<double> exactEdge(const View &mine, double edge, bool start, const QList<Reference> &others, Span room = {-1e9,1e9},
                                double duration = 1e9);
}
