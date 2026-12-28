#pragma once
#include "EpisodeAudio.h"
#include <algorithm>

namespace EpisodeAudio {
// Algorithm 2 reports one word per hop. The timestamp is the midpoint
// of the filter support, not the first sample of the hop.
constexpr double step = 1365. / 11025;
constexpr double midpoint = (19 * 1365. + 2731) / 11025 / 2;
inline double scanStart(bool ending, double duration) {
    return ending ? std::max(duration / 2., duration - 600.) : 0.;
}
inline double length(Span s) { return s.second - s.first; }
inline Span shifted(Span s, double offset) { return {s.first + offset, s.second + offset}; }
inline bool agrees(Span a, Span b) {
    return qAbs(a.first - b.first) <= 3 && qAbs(a.second - b.second) <= 3;
}
inline bool encloses(Span a, Span b) {
    return length(a) > length(b) + 3 && a.first <= b.first && a.second >= b.second;
}
// Whether b is part of a, within the same 3 seconds.
inline bool contains(Span a, Span b) { return a.first <= b.first + 3 && a.second >= b.second - 3; }
struct Match {
    Span span;
    bool strong;
    bool hasTrailingFootage = false;
};
Words fingerprint(const QByteArray &pcm);
bool sameRecording(const Words &a, const Words &b);
QList<Match> matches(const Words &a, const Words &b, bool ending = false, double aEnd = 0, double bEnd = 0);
Span confirmed(const Words &a, const Words &b, Span known, bool ending = false);
double visualCorrection(const QByteArray &a, const QByteArray &b, bool start);
}
