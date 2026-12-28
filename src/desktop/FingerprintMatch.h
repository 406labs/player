#pragma once
#include "EpisodeAudio.h"
#include <algorithm>
#include <memory>
#include <optional>

namespace EpisodeAudio {
// Algorithm 2 reports one word per hop. The timestamp is the midpoint
// of the filter support, not the first sample of the hop.
constexpr double step = 1365. / 11025;
constexpr double midpoint = (19 * 1365. + 2731) / 11025 / 2;
inline double length(Span s) { return s.second - s.first; }
inline Span shifted(Span s, double offset) { return {s.first + offset, s.second + offset}; }
inline bool agrees(Span a, Span b) {
    return qAbs(a.first - b.first) <= 3 && qAbs(a.second - b.second) <= 3;
}
inline bool encloses(Span a, Span b) {
    return length(a) > length(b) + 3 && a.first <= b.first && a.second >= b.second;
}
// Fingerprints of one stretch of a file, from offset on.
struct Part {
    Words words;
    double offset = 0;
    bool last = true; // Whether it runs to the end of the sound, rather than being cut there.
    double time(int word) const { return offset + word*step + midpoint; }
};
// What two recordings have in common, in the time of each.
struct Shared {
    Span a, b;
    double bits = 32; // Average difference between the fingerprints, of 32.
    bool strong = false;
};
// Takes mono 16-bit sound at 11025 Hz as it arrives, so a long file is never in memory as a whole.
class Fingerprinter {
public:
    Fingerprinter();
    ~Fingerprinter();
    void feed(const QByteArray &pcm);
    Words finish();
private:
    struct Context;
    std::unique_ptr<Context> context;
};
bool sameRecording(const Words &a, const Words &b);
// Everything of at least minimum seconds that both parts contain. The durations are those of the whole files.
// A template is a piece cut from a file, so what it shares may go on past its edges.
QList<Shared> shared(const Part &a, double aDuration, const Part &b, double bDuration, double minimum, bool bIsTemplate = false);
Span confirmed(const Words &a, const Words &b, Span known, bool ending = false);
double visualCorrection(const QByteArray &a, const QByteArray &b, bool start);
// How much each pixel changed since the frame before, of 255, on average.
struct Change { double time = 0, amount = 0; };
// The cut where a segment starts or ends. Of several, it's the one nearest to its middle: showing a moment of the
// segment is better than cutting off some of the scene next to it.
std::optional<double> pictureCut(const QList<Change> &changes, Span within, bool start);
}
